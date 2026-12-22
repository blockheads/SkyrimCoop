"""Menus that players open while the party plays on."""
from contextlib import contextmanager

from .actors import host_npc
from .inventory import chest_list, open_menus, placed_refs, wait_menu
from .physics import place_before
from ..checks import Missing, dialogue, menus as rules, tools
from ..checks.actors import positioned
from ..checks.inventory import equals, menu_state, ready
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample, until
from ..common import (
    ACTIVATE_KEY, AMREN, COOKING_SPIT, ENTER_KEY, ESCAPE_KEY, GOLD, IN_FURNITURE, ITEM_LISTS, JOURNAL_QUESTS, MENU_RIGHT_KEY,
    QUANTITY_PROMPT, SPEECH_SKILL, TAB_KEY,
)

BARTER, CONTAINER, JOURNAL = "BarterMenu", "ContainerMenu", "Journal Menu"
ITEM_NAMES = ITEM_LISTS + ".ItemsListHolder.List_mc.entryList"
CARD = "_root.Menu_mc.ItemCard_mc."
CATEGORY = "_root.Menu_mc.InventoryLists_mc.currentState"
BOOK = 0x1ACD1
BELETHOR = "00013BA1"
VENDOR = 0x1A672  # Belethor himself


def assert_live(ctx, game, menu):
    """Check the native pause flags through regeneration and the host clock deadline."""
    def read():
        flags = ctx.menu_flags(game, menu)
        if problems := rules.running(flags):
            sample(ctx, f"{menu} simulation", flags, problems)
            raise ctx.failure(f"{menu}: " + " | ".join(problems))
        status = ctx.game(game).read_status(live=True) or {}
        host = status if game in ("", "host") else ctx.game("host").read_status(live=True) or {}
        player = (status.get("world") or {}).get("20") or {}
        clock = (host.get("game") or {}).get("time") or {}
        return dict(flags, stamina=(player.get("values") or {}).get("stamina"),
                    hour=clock.get("hour"), raw_days=clock.get("raw_days"))

    try:
        before = check(ctx, f"{menu} before regeneration", read(), rules.initial)
    except Missing as error:
        raise Inconclusive(f"{menu} before regeneration: {error}") from error
    until(ctx, f"[{game or 'host'}] stamina recovers with {menu} open", read,
          lambda r: rules.stamina(r, before["stamina"]), 15)
    until(ctx, f"host clock advances with {menu} still running", read, lambda r: rules.simulation(r, before), 5)


def damage_stamina(ctx, game):
    ctx.console_on(game, "player.restoreav stamina 1000")
    ctx.console_on(game, "player.damageav stamina 70")


def close(ctx, game, menu):
    """Tab with no menu open would open the journal."""
    if menu in ctx.menus(game, required=True):
        ctx.tap_key(game, TAB_KEY)
        wait_menu(ctx, game, menu, False, 10)


class OpenMenu:
    """One player's menu in the running world."""

    def __init__(self, ctx, player, name):
        self.ctx, self.player, self.name = ctx, player, name

    def expect_world_runs(self):
        """The player spends stamina. It recovers and the host's clock moves with the menu still open."""
        damage_stamina(self.ctx, self.player)
        assert_live(self.ctx, self.player, self.name)

    def expect_still_open(self):
        check(self.ctx, f"[{self.player}] {self.name} stayed open", open_menus(self.ctx, self.player),
              lambda names: menu_state(names, self.name, True))

    def expect_closed(self):
        """Skyrim closes the menu without a key press."""
        wait_menu(self.ctx, self.player, self.name, False, 5,
                  description=f"[{self.player}] {self.name} closes on its own")

    def expect_input_back(self):
        until(self.ctx, f"[{self.player}] takes input after {self.name}", lambda: self.ctx.takes_input(self.player),
              ready, 5)

    def close(self):
        close(self.ctx, self.player, self.name)


class Journal(OpenMenu):
    def objectives(self, quest):
        """The player highlights a quest. What its objectives say on the page."""
        def value(path):
            return self.ctx.menu_var(self.player, self.name, JOURNAL_QUESTS + path)

        def listed():
            rows = range(rules.list_length(value("TitleList.entryList.length")))
            return {value(f"TitleList.entryList.{i}.formID"): value(f"TitleList.entryList.{i}.text") for i in rows}

        titles = until(self.ctx, f"[{self.player}] the journal lists quest {quest:X}", listed,
                       lambda rows: [] if quest in rows else [f"lists {rows}"], 10)
        self.ctx.select_entry(self.player, self.name, JOURNAL_QUESTS + "TitleList", titles[quest])
        count = until(self.ctx, f"[{self.player}] its objectives are listed",
                      lambda: value("ObjectiveList.entryList.length"),
                      lambda n: [] if rules.list_length(n) else ["no objectives"], 5)
        return [value(f"ObjectiveList.entryList.{i}.text") for i in range(rules.list_length(count))]

    def try_other_difficulty(self):
        """Keep the values in the reply to the change, before the next frame could correct them."""
        self.host_difficulty = self.ctx.difficulty("host")
        self.tried = self.ctx.player_command(
            self.player, {"cmd": "difficulty", "value": 0 if self.host_difficulty else 1})

    def expect_host_difficulty(self):
        check(self.ctx, f"[{self.player}] keeps the host's difficulty", self.tried,
              lambda row: rules.difficulty(row, self.host_difficulty))

    def expect_world_paused(self):
        check(self.ctx, "the offline journal pauses", self.ctx.menu_flags(self.player, self.name), rules.paused)


@contextmanager
def opened(ctx, player, name, kind=OpenMenu, *, seconds=10):
    """Wait for a menu the player has just asked for and close it at the end."""
    try:
        wait_menu(ctx, player, name, True, seconds)
        yield kind(ctx, player, name)
    finally:
        with cleanup(ctx):
            close(ctx, player, name)


@contextmanager
def opened_container(ctx, player, ref):
    """The player opens it. Before its lists show, the menu drops keys."""
    ctx.activate_on(player, ref)
    with opened(ctx, player, CONTAINER) as menu:
        chest_list(ctx, player)
        yield menu


@contextmanager
def journal(ctx, player):
    until(ctx, f"[{player}] takes input before the journal", lambda: ctx.takes_input(player), ready, 10, setup=True)
    ctx.tap_key(player, ESCAPE_KEY)
    with opened(ctx, player, JOURNAL, Journal) as menu:
        yield menu


def objectives(ctx, quest):
    """What each player's own journal says about a quest."""
    said = {}
    for who in ("host", "guest"):
        with journal(ctx, who) as page:
            said[who] = page.objectives(quest)
    return said


@contextmanager
def guest_offline(ctx):
    """The guest leaves the session and joins again at the end."""
    ctx.disconnect_client()
    try:
        yield
    finally:
        with cleanup(ctx):
            ctx.rejoin_client()


@contextmanager
def restrained_npc(ctx, base):
    """An NPC on the stage, by its form on each game."""
    with host_npc(ctx, base, restrained=True) as (npc, _, copy):
        yield {"host": npc, "guest": copy}


@contextmanager
def reading(ctx, player):
    """The player opens a book lying in the world."""
    before = {who: set(placed_refs(ctx, who, BOOK, enabled=False)) for who in ("host", "guest")}
    made = {}

    def added():
        for who, old in before.items():
            made[who] = placed_refs(ctx, who, BOOK, old)
        return made

    try:
        ctx.console_on("host", f"player.placeatme {BOOK:X} 1")
        until(ctx, "both games show one new book", added, tools.one_each, 5)
        ref, = made[player]
        place_before(ctx, player, ref, 100)
        ctx.activate_on(player, ref)
        with opened(ctx, player, "Book Menu") as menu:
            yield menu
    finally:
        # Console deletion of a created item is local to the game that issued it.
        for who, refs in made.items():
            for ref in refs:
                with cleanup(ctx):
                    ctx.console_on(who, f"{ref:X}.disable")
                    ctx.console_on(who, f"{ref:X}.markfordelete")


@contextmanager
def training(ctx, player):
    with restrained_npc(ctx, AMREN) as trainer:
        ctx.player_script_call(player, "Game", "ShowTrainingMenu", [{"form": trainer[player]}])
        with opened(ctx, player, "Training Menu") as menu:
            yield menu


@contextmanager
def trading(ctx, player):
    with merchant(ctx) as trader, trader.shop(player) as menu:
        yield menu


@contextmanager
def cooking(ctx, player):
    try:
        place_before(ctx, player, COOKING_SPIT, 100)
        ctx.activate_on(player, COOKING_SPIT)
        until(ctx, f"[{player}] reaches the spit", lambda: ctx.sit_state(player, 0x14),
              lambda value: equals(value, IN_FURNITURE, "sit state"), 15)
        with opened(ctx, player, "Crafting Menu") as menu:
            yield menu
    finally:
        with cleanup(ctx):
            if ctx.sit_state(player, 0x14) == IN_FURNITURE:
                ctx.activate_on(player, COOKING_SPIT)
            until(ctx, f"[{player}] finishes leaving the spit", lambda: ctx.sit_state(player, 0x14),
                  lambda value: equals(value, 0, "sit state"), 10)


@contextmanager
def merchant(ctx):
    with restrained_npc(ctx, BELETHOR) as forms:
        yield Merchant(ctx, forms)


class Merchant:
    def __init__(self, ctx, forms):
        self.ctx, self.forms = ctx, forms

    @contextmanager
    def shop(self, player):
        place_before(self.ctx, player, self.forms[player], 110)
        self.ctx.player_script_call(player, "Actor", "ShowBarterMenu", on=self.forms[player])
        with opened(self.ctx, player, BARTER) as menu:
            yield menu

    def leaves_guest(self):
        self.ctx.console_on("host", f"{self.forms['host']:X}.moveto {self.ctx.client_on_host():X} 700 0 0")

    def dies(self):
        self.ctx.console_on("host", f"{self.forms['host']:X}.kill")


@contextmanager
def amren(ctx):
    with restrained_npc(ctx, AMREN) as forms:
        yield FallingNpc(ctx, forms)


class FallingNpc:
    """An NPC that gravity pulls down while both players read their journals."""

    def __init__(self, ctx, forms):
        self.ctx, self.forms = ctx, forms

    def lift(self):
        x, y, self.floor = check(self.ctx, "Amren's floor", self.ctx.host_npc_state(self.forms["host"]).get("position"),
                                 positioned, setup=True)
        self.ctx.player_command("host", {"cmd": "move_actor", "actor": self.forms["host"],
                                         "position": [x, y, self.floor + 400]})

    def expect_lifted(self):
        self.expect_height({"host": 200, "guest": 100}, falling=False, seconds=5)

    def expect_landed(self):
        self.expect_height({"host": 80, "guest": 80}, falling=True, seconds=10)

    def expect_height(self, limits, *, falling, seconds):
        for who, rise in limits.items():
            until(self.ctx, f"[{who}] sees Amren {'fall' if falling else 'raised'}", lambda: self.watch(who),
                  lambda row: rules.height(row, self.floor, rise, falling=falling), seconds)

    def watch(self, who):
        """His height on one game. A journal that closes meanwhile ends the watch."""
        statuses = {game: self.ctx.game(game).read_status(live=True) or {} for game in ("host", "guest")}
        row = {game: status.get("menus") for game, status in statuses.items()}
        if problems := rules.journals(row):
            sample(self.ctx, "a journal closed during the fall", row, problems)
            raise self.ctx.failure(" | ".join(problems))
        if who == "host":
            actors = (statuses[who].get("player") or {}).get("local_actors") or {}
            row["position"] = actors.get(str(self.forms[who]), {}).get("position")
        else:
            row["position"] = (statuses[who].get("actors") or {}).get(str(self.forms[who]), {}).get("actual")
        return row


def speech(ctx, game):
    host, guest = (ctx.skill(who, SPEECH_SKILL) for who in ("host", "guest"))
    return dict(trader=host, other=guest) if game in ("", "host") else dict(trader=guest, other=host)


def shop_menus(ctx, game):
    other = "guest" if game in ("", "host") else "host"
    return dict(trader=open_menus(ctx, game), other=open_menus(ctx, other))


def shop_open(ctx, game):
    row = shop_menus(ctx, game)
    if problems := rules.merchant_menus(row):
        sample(ctx, "only the trader keeps barter open", row, problems)
        raise ctx.failure(" | ".join(problems))
    return row


def readable(value):
    """Evidence only: an unreadable value is recorded as such and changes no verdict."""
    try:
        return value()
    except GameCrash:
        raise
    except (Missing, Inconclusive, TestFailure) as error:
        return f"no reading: {error}"


def record_purchase(ctx, game, shown):
    """What could explain a press that bought nothing, read after the outcome."""
    entry = ITEM_LISTS + ".ItemsList.selectedEntry."
    flags = readable(lambda: ctx.menu_flags(game, BARTER))
    sample(ctx, "the purchase's selection, till and messages", dict(
        entry={field: readable(lambda: ctx.menu_var(game, BARTER, entry + field)) for field in ("text", "count", "enabled")},
        menu_till=flags.get("merchant_gold") if isinstance(flags, dict) else flags,
        till=readable(lambda: ctx.game("host").rpc(
            {"cmd": "item_count", "object": VENDOR, "item": GOLD, "vendor": True})),
        messages_before=shown, messages=readable(lambda: ctx.hud_messages(game))))


def buy_first(ctx, game):
    def movie(path):
        return dict(shop_open(ctx, game), value=ctx.menu_var(game, BARTER, path))

    shown = readable(lambda: ctx.hud_messages(game))
    until(ctx, "the merchant's categories take input", lambda: movie(CATEGORY),
          lambda r: dialogue.expect("list state", r["value"], 1), 10)
    ctx.tap_key(game, MENU_RIGHT_KEY)
    until(ctx, "the merchant's item list takes input", lambda: movie(CATEGORY),
          lambda r: dialogue.expect("list state", r["value"], 2), 10)
    price = until(ctx, "the purchase has a price", lambda: movie(CARD + "itemInfo.value"),
                  lambda r: rules.price(r["value"]), 10)["value"]
    who = "guest" if game in ("guest", "client") else "host"
    before = ctx.item_count(who, 0x14, GOLD)
    ctx.tap_key(game, ACTIVATE_KEY)
    # One press: a stack asks how many, a single item is paid at once. Neither, the press is never repeated.
    try:
        row = until(ctx, "the purchase asks how many or is paid",
                    lambda: dict(prompt=ctx.menu_var(game, BARTER, QUANTITY_PROMPT),
                                 gold=ctx.item_count(who, 0x14, GOLD), before=before, price=price),
                    rules.purchase_step, 5)
    except GameCrash:
        raise
    except (Inconclusive, TestFailure):
        record_purchase(ctx, game, shown)
        raise
    record_purchase(ctx, game, shown)
    if row["gold"] >= before:
        ctx.tap_key(game, ENTER_KEY)


def expect_speech(ctx, game, before):
    def progress():
        state = shop_open(ctx, game)
        skills = speech(ctx, game)
        if skills["other"] != before["other"]:
            check(ctx, "the non-trader's Speech changed", skills, lambda row: rules.purchase(row, before))
        return dict(state, skills=skills, before=before)

    until(ctx, "only the trader gains Speech", progress, lambda r: rules.purchase(r["skills"], r["before"]), 15)


def item_list(ctx, game, menu):
    menus = open_menus(ctx, game)
    if problems := menu_state(menus, menu, True):
        sample(ctx, "item list closed", menus, problems)
        raise ctx.failure(f"{menu} closed during list refresh")
    count = rules.list_length(ctx.menu_var(game, menu, ITEM_NAMES + ".length"))
    return dict(menus=menus, entries=[ctx.menu_var(game, menu, f"{ITEM_NAMES}.{i}.text") for i in range(count)])
