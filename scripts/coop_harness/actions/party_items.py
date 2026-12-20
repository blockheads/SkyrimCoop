"""Items a quest holds. Every player carries the one item until it is dropped, sold or taken by the story.

See docs/re/systems/inventory-changes.md, "Party items"."""
from contextlib import contextmanager

from .barter import CATEGORIES, ITEMS, MENU, Customer
from .inventory import bags, count_now, placed_refs, remove_surplus
from ..checks import Missing, difference, inventory, items as rules, menus
from ..common import DOWN_KEY, GOLD, IRON_SWORD, ITEM_LISTS, MENU_RIGHT_KEY, NIGHTSHADE, PLAYER_BASE, UP_KEY
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

PLAYERS = rules.PLAYERS
GOLDEN_CLAW, ARVELS_JOURNAL, BUCKET = 0x39647, 0x39654, 0x747FB
NAMES = {GOLDEN_CLAW: "Golden Claw", ARVELS_JOURNAL: "Arvel's Journal", IRON_SWORD: "Iron Sword", BUCKET: "Bucket"}

CLAW_QUEST, ARVEL = 0x39645, 0x39655  # MS13
CLAW_ALIAS, JOURNAL_ALIAS = 11, 16  # a quest object, and one that can be dropped and sold
ALIAS_EXTRA = 136  # ExtraAliasInstanceArray, on the real stack the host's player holds

BELETHOR = "13BA1"
GATHERING_QUEST, GATHERED = 0x53308, 0xFE699  # Ingun's, and its FFR04NightshadeCount


def stacks(ctx, item):
    return {who: [stack for stack in ctx.item_stacks(who) if stack["item"] == item] for who in PLAYERS}


def start_without(ctx, *items):
    for item in items:
        check(ctx, f"neither player starts with {item:X}", bags(ctx, item),
              lambda row: rules.held(row, host=0, guest=0), setup=True)


def leave_behind(ctx, item):
    """Each player gives up any of its own, so that the next one is the scenario's."""
    for who in PLAYERS:
        remove_surplus(ctx, who, item)
    until(ctx, f"neither player carries {item:X}", lambda: bags(ctx, item),
          lambda row: rules.held(row, host=0, guest=0), 10, setup=True)


@contextmanager
def own_gold_kept(ctx):
    """Each player leaves with no more gold than it came with."""
    start = until(ctx, "both purses at the start", ctx.carried_gold, inventory.balances, 10, setup=True)
    try:
        yield
    finally:
        for who in PLAYERS:
            with cleanup(ctx):
                if (gained := count_now(ctx, who, 0x14, GOLD) - start[who]) > 0:
                    ctx.console_on(who, f"player.removeitem f {gained}")


def expect_once(ctx, description, read, problems, seconds):
    """It happens, and is unchanged when all that the host sent before a marker has arrived."""
    first = until(ctx, description, read, problems, seconds)
    ctx.screen_marker("host", "guest")
    return check(ctx, f"{description}, once", read(),
                 lambda row: problems(row) + difference("a moment later", row, first))


def expect_party_item(ctx, item, *, seconds=10):
    """Every player carries one marked item. The host's is the quest's real one."""
    until(ctx, f"every player carries one {rules.MARK}{NAMES[item]}",
          lambda: dict(counts=bags(ctx, item), stacks=stacks(ctx, item)),
          lambda row: rules.party_item(row, NAMES[item]), seconds)
    ctx.expect_stack_extra("host", 0x14, item, ALIAS_EXTRA)


class LooseItems:
    """What lies in each world beyond what did at the start."""

    def __init__(self, ctx, item):
        self.ctx, self.item = ctx, item
        self.before = {who: set(placed_refs(ctx, who, item)) for who in PLAYERS}

    def read(self, who):
        return sorted(set(placed_refs(self.ctx, who, self.item)) - self.before[who])

    def pick_up(self, who):
        ref, = until(self.ctx, f"[{who}] one item lies in its world", lambda: self.read(who),
                     rules.one_loose_item, 10)
        self.ctx.player_command(who, {"cmd": "activate", "object": ref})
        for game in PLAYERS:
            until(self.ctx, f"[{game}] the item is gone after {who} picked it up", lambda: self.read(game),
                  lambda refs: inventory.equals(refs, [], "loose items"), 10)

    def clear(self):
        """Nothing of the scenario's stays in a bag or on the floor."""
        for who in PLAYERS:
            with cleanup(self.ctx):
                remove_surplus(self.ctx, who, self.item)
            with cleanup(self.ctx):
                for ref in self.read(who):
                    self.ctx.console_on(who, f"{ref:X}.disable")
                    self.ctx.console_on(who, f"{ref:X}.markfordelete")


@contextmanager
def quest_item(ctx, item, alias=JOURNAL_ALIAS):
    """The Golden Claw's quest, its alias holding an item that lies before the host."""
    if item == IRON_SWORD:
        check(ctx, "neither player starts with a quest sword", stacks(ctx, item), rules.unmarked, setup=True)
        leave_behind(ctx, item)
    else:
        start_without(ctx, item)
    loose = LooseItems(ctx, item)
    try:
        yield QuestItem(ctx, item, loose, ctx.alias_item(item, quest=CLAW_QUEST, alias=alias)["ref"])
    finally:
        with cleanup(ctx):
            ctx.console_on("host", f"resetquest {CLAW_QUEST:X}")
        loose.clear()


def golden_claw(ctx):
    return quest_item(ctx, GOLDEN_CLAW, CLAW_ALIAS)


class QuestItem:
    def __init__(self, ctx, item, loose, original):
        self.ctx, self.item, self.loose, self.original = ctx, item, loose, original

    def pick_up(self, who):
        self.loose.pick_up(who)

    def drop(self, who):
        self.ctx.player_command(who, {"cmd": "drop", "item": self.item})

    def remove_by_base(self):
        """The console gives RemoveItem no stack list. A Papyrus call can supply one."""
        self.ctx.console_on("host", f"player.removeitem {self.item:X} 1")
        until(self.ctx, "host RemoveItem clears the party's item", lambda: bags(self.ctx, self.item),
              lambda row: rules.held(row, host=0, guest=0), 5)

    def script_takes(self):
        """A quest's script takes it from the host's player."""
        self.ctx.script_call("host", "ObjectReference", "RemoveItem", [{"form": self.item}, 1, True, None], on="player")

    def expect_everyone_carries_one(self):
        expect_party_item(self.ctx, self.item)

    def expect_still_one_each(self):
        self.ctx.hold()
        self.ctx.screen_marker("host", "guest")
        check(self.ctx, f"still one {NAMES[self.item]} per player", bags(self.ctx, self.item),
              lambda row: rules.held(row, host=1, guest=1))

    def expect_nobody_carries_one(self):
        until(self.ctx, f"nobody carries the {NAMES[self.item]}", lambda: bags(self.ctx, self.item),
              lambda row: rules.held(row, host=0, guest=0), 10)

    def expect_original_on_the_floor(self):
        """The host's world has the quest's own reference back, not a new one."""
        until(self.ctx, f"[host] the quest's own {self.original:X} lies in its world", lambda: self.loose.read("host"),
              lambda refs: inventory.equals(refs, [self.original], "loose items"), 10)


@contextmanager
def belethors_counter(ctx):
    """Belethor beside both players, all three with money to trade."""
    npc, _, copy = ctx.spawn_host_npc(BELETHOR, restrained=True)
    customers = dict(host=SwordTrader(ctx, "host", npc, 270), guest=SwordTrader(ctx, "guest", copy, 90))
    try:
        with own_gold_kept(ctx):
            for who in PLAYERS:
                ctx.console_on(who, "player.additem f 500")
            ctx.console_on("host", f"{npc:X}.additem f 1000")
            until(ctx, "both players have money", ctx.carried_gold, lambda row: rules.funded(row, 500), 10, setup=True)
            yield Counter(ctx, customers)
    finally:
        for customer in customers.values():
            with cleanup(ctx):
                customer.close_menu()
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


class Counter:
    def __init__(self, ctx, customers):
        self.ctx, self.customers = ctx, customers
        self.purses = None

    @contextmanager
    def open(self, who):
        customer = self.customers[who]
        self.purses = until(self.ctx, "both purses before the trade", self.ctx.carried_gold, inventory.balances, 10,
                            setup=True)
        customer.open_menu()
        yield customer
        customer.close_menu()

    def expect_purse_change(self, *, host, guest):
        until(self.ctx, f"purses change by host {host}, guest {guest}", self.ctx.carried_gold,
              lambda row: rules.purse_change(row, self.purses, host=host, guest=guest), 10)


class SwordTrader(Customer):
    """Sells the party's sword from the player's list, or buys it back from the merchant's."""
    stock = None

    def open_menu(self):
        ctx = self.ctx
        ctx.place_before(self.game, self.merchant, 110, bearing=self.bearing)
        ctx.player_script_call(self.game, "Actor", "ShowBarterMenu", on=self.merchant)
        self.wait_for_panel(CATEGORIES)

    def sell_sword(self):
        return self.trade(self.ctx.player_command(self.game, {"cmd": "form", "form": PLAYER_BASE}).get("name"))

    def buy_sword(self):
        self.stock = self.merchant_stock(IRON_SWORD).count
        return self.trade("Belethor")

    def trade(self, owner):
        """One press on the sword in that owner's list. Returns the price on its card."""
        sword = rules.MARK + NAMES[IRON_SWORD]
        self.choose_category((owner, "WEAPONS"))
        self.ctx.tap_key(self.game, MENU_RIGHT_KEY)
        self.wait_for_panel(ITEMS)
        return int(self.trade_one(sword))

    def choose_category(self, category):
        ctx, listing = self.ctx, ITEM_LISTS + ".CategoriesList"

        def cursor():
            return ctx.menu_var(self.game, MENU, listing + ".selectedIndex")

        try:
            count = menus.list_length(ctx.menu_var(self.game, MENU, listing + ".entryList.length"))
            names = [ctx.menu_var(self.game, MENU, f"{listing}.entryList.{i}.text") for i in range(count)]
            selected = inventory.number(cursor(), "category highlight")
        except Missing as error:
            raise Inconclusive(f"[{self.game}] barter categories: {error}") from error
        check(ctx, f"[{self.game}] barter offers {category}", names, lambda row: rules.category_shown(row, category))
        wanted = rules.category_index(names, category)
        for _ in names:
            if selected == wanted:
                return
            ctx.tap_key(self.game, DOWN_KEY if selected < wanted else UP_KEY)
            selected = until(ctx, f"[{self.game}] the category highlight moves", cursor,
                             lambda row: menus.highlight_moved(row, selected), 5)
        if selected != wanted:
            raise ctx.failure(f"[{self.game}] barter never reached {category}, last highlight {selected}")

    def expect_sword_left_stock(self):
        # The shop's chest can hold ordinary swords. Belethor himself must give up the party's last one.
        until(self.ctx, "[host] Belethor gave up the sword", lambda: self.merchant_stock(IRON_SWORD),
              lambda stock: difference("merchant swords", stock.count, self.stock - 1)
              + difference("carried swords", stock.carried.count, 0), 5)


@contextmanager
def arvel_with_the_claw(ctx):
    """Arvel stands before both players, free of his web, the claw and his journal in his pockets."""
    ctx.needs_save("LateOutsideHelgen")
    start_without(ctx, GOLDEN_CLAW, ARVELS_JOURNAL)
    scene = ArvelsPockets(ctx)
    try:
        for stage in (10, 30):
            ctx.console_on("host", f"setstage {CLAW_QUEST:X} {stage}")
            scene.wait_stage(stage, setup=True)
        ctx.stage({"npcs": [{"name": "arvel", "ref": ARVEL, "frozen": False}],
                   "players": {"host": {"near": "arvel", "gap": 150},
                               "guest": {"near": "arvel", "gap": 150, "bearing": 90}}})
        ctx.console_on("host", f"{ARVEL:X}.setghost 0")  # PF_MS13ArvelWebForcegreetPack ghosts him
        yield scene
    finally:
        with cleanup(ctx):
            ctx.unstage()
        for item in (GOLDEN_CLAW, ARVELS_JOURNAL):
            for who in PLAYERS:
                with cleanup(ctx):
                    remove_surplus(ctx, who, item)


class ArvelsPockets:
    def __init__(self, ctx):
        self.ctx = ctx

    def host_kills_him(self):
        self.ctx.kill("arvel")

    def guest_takes_everything(self):
        self.ctx.take("client", "arvel")

    def wait_stage(self, stage, *, setup=False):
        until(self.ctx, f"MS13 stage {stage} in both journals",
              lambda: {who: self.ctx.quest_stage(who, CLAW_QUEST) for who in PLAYERS},
              lambda row: inventory.counts(row, dict.fromkeys(PLAYERS, stage)), 10, setup=setup)

    def expect_claw_found_in_both_journals(self):
        self.wait_stage(40)

    def expect_everyone_carries_the_claw(self):
        expect_party_item(self.ctx, GOLDEN_CLAW, seconds=5)

    def expect_everyone_carries_the_journal(self):
        expect_party_item(self.ctx, ARVELS_JOURNAL)


@contextmanager
def inguns_nightshade(ctx):
    """Ingun's quest gathers Nightshade and neither player has any."""
    start_without(ctx, NIGHTSHADE)
    loose = LooseItems(ctx, NIGHTSHADE)
    try:
        ctx.console_on("host", f"setstage {GATHERING_QUEST:X} 20")
        until(ctx, "[host] Ingun's quest gathers", lambda: ctx.quest_stage("host", GATHERING_QUEST),
              lambda stage: inventory.equals(stage, 20, "stage"), 10, setup=True)
        yield Gathering(ctx, loose)
    finally:
        loose.clear()
        with cleanup(ctx):
            ctx.console_on("host", "set FFR04NightshadeCount to 0")


class Gathering:
    def __init__(self, ctx, loose):
        self.ctx, self.loose = ctx, loose

    def find(self, who):
        """A fresh Nightshade lies at the party's feet, and that player picks it up."""
        self.ctx.console_on("host", f"player.placeatme {NIGHTSHADE:X} 1")
        self.loose.pick_up(who)

    def drop(self, who):
        self.ctx.player_command(who, {"cmd": "drop", "item": NIGHTSHADE, "plain": True})

    def expect_counted(self, *, host, guest):
        until(self.ctx, f"[host] the quest counts the host's {host} and the guest's {guest}",
              lambda: bags(self.ctx, NIGHTSHADE) | {"global": self.ctx.global_value("host", GATHERED)},
              lambda row: rules.quest_count(row, host=host, guest=guest), 10)
