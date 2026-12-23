"""A visit to Whiterun: the guest shops and breaks the law, the party waits, and the host goes back to an earlier save."""
from contextlib import ExitStack, contextmanager
from dataclasses import dataclass

from . import dialogue as talk, menus as shop, solo_save
from .actors import spawn_session
from .inventory import guest_record, wait_count, wait_menu
from .journeys import PLAYER, carried, close_menu, expect_host_menu_closed, expect_kept, faded_in, restore_carried
from .rest import party_rest
from .travel import starting_cell
from ..checks import PLAYERS, dialogue, inventory, join, menus, travel
from ..checks.inventory import equals
from ..checks.session import differences
from ..common import GOLD, HOME_CELL, SWEETROLL, TAB_KEY
from ..errors import cleanup
from ..evidence import check, until

STORE, BELETHOR = "WhiterunBelethorsGeneralGoods", 0x1A672
SPENDING_MONEY = 10000


@contextmanager
def town_visit(ctx):
    """Both players go home afterwards with their own items and gold. The saves made here are removed."""
    home, bags = starting_cell(ctx, "host"), carried(ctx)
    try:
        with ExitStack() as files:
            yield TownVisit(ctx, files)
    finally:
        close_menu(ctx, shop.BARTER)
        with cleanup(ctx):
            if any(ctx.dialogue(who).get("speaker") for who in PLAYERS):
                ctx.close_dialogues()
        restore_carried(ctx, bags)
        with cleanup(ctx):
            if ctx.player_cell("host") != home:
                ctx.both_go(HOME_CELL)


@dataclass(frozen=True)
class Saved:
    """One host save and the party it must bring back."""
    name: str
    key: str
    level: int
    names: dict
    positions: dict
    sweet_rolls: int


class TownVisit:
    def __init__(self, ctx, files):
        self.ctx, self.files = ctx, files

    # Belethor's shop

    def go_to_belethor(self):
        """Both players enter with enough gold of their own for a purchase."""
        ctx = self.ctx
        ctx.both_go(STORE)
        until(ctx, "[host] Belethor is loaded", lambda: (ctx.actor_state("host", BELETHOR).get("placement") or {}).get("has_3d"),
              lambda loaded: equals(loaded, True, "has 3D"), 15, setup=True)
        self.belethor = ctx.copy_of("guest", spawn_session(ctx, BELETHOR))
        for who in PLAYERS:
            ctx.console_on(who, f"player.additem {GOLD:X} {SPENDING_MONEY}")
        until(ctx, "both players carry spending money", ctx.carried_gold,
              lambda row: travel.funded(row, SPENDING_MONEY), 10, setup=True)

    def guest_talks_to_belethor(self):
        self.ctx.place_before("guest", self.belethor, 110)
        faded_in(self.ctx, self.belethor, "Belethor")
        self.ctx.activate_on("guest", self.belethor)
        talk.background(self.ctx, BELETHOR)
        talk.wait_open(self.ctx, "client", self.belethor)

    def expect_host_dialogue_closed(self):
        check(self.ctx, "the guest's talk opens nothing on the host's screen", self.ctx.dialogue("host"), dialogue.menu_closed)

    def guest_asks_whats_for_sale(self):
        """The guest picks the sale line from the list both games share. Only its own shop opens."""
        ctx = self.ctx
        until(ctx, "[guest] Belethor offers barter", lambda: ctx.dialogue("guest"), menus.merchant_offer, 30)
        choices = ctx.client_shows_hosts_list("at Belethor's shop")
        topic = next((topic for topic, _, text in choices if "sale" in text.lower()), None)
        if topic is None:
            raise ctx.failure(f"the sale line disappeared from the shared list {choices}")
        self.gold, self.bags, self.speech = ctx.player_golds(), carried(ctx), shop.speech(ctx, "client")
        ctx.pick_with_keys("guest", topic)
        wait_menu(ctx, "client", shop.BARTER, True, 15)
        expect_host_menu_closed(ctx, shop.BARTER)

    def guest_buys_first_item(self):
        """One purchase in the menu. Only the guest's Speech improves."""
        shop.buy_first(self.ctx, "client")
        shop.expect_speech(self.ctx, "client", self.speech)

    def expect_guest_paid_and_got_it(self):
        self.paid = purchase(self.ctx, self.gold, self.bags)

    def guest_leaves_shop(self):
        """Tab goes back to a conversation that still takes a choice."""
        ctx = self.ctx
        ctx.tap_key("guest", TAB_KEY)
        wait_menu(ctx, "client", shop.BARTER, False, 5)
        talk.ready(ctx, "client", 15, description="the returned dialogue accepts input")
        ctx.close_dialogues()

    def expect_paid_once(self):
        self.ctx.wait_golds("the guest's gold stays at a single payment", self.paid)

    def go_home(self):
        self.ctx.both_go(HOME_CELL)

    def guest_waits_past_midnight(self):
        """The guest's wait counts down on both screens, moves both calendars and heals the guest."""
        with party_rest(self.ctx) as rest:
            rest.hurt("guest")
            rest.set_evening()
            rest.begin_wait("guest", hours=4)
            rest.expect_over()
            rest.expect_next_morning()
            rest.expect_healed("guest")

    # An earlier save

    def guest_carries_sweet_rolls(self):
        """Noon, three more sweet rolls and a host that knows about them."""
        ctx = self.ctx
        ctx.console_on("host", "set gamehour to 12")
        until(ctx, "the guest's clock shows noon", lambda: ctx.calendar("guest"),
              lambda clock: travel.hour_agreement(dict(host=dict(hour=12), guest=clock)), 10, setup=True)
        self.character = ctx.player_record("guest")
        self.sweet_rolls = self._more_sweet_rolls(3)
        expect_kept(ctx, self.character["key"], items={SWEETROLL: self.sweet_rolls})

    def _more_sweet_rolls(self, count):
        ctx = self.ctx
        before = until(ctx, "the guest's sweet rolls are readable", lambda: ctx.item_count("guest", PLAYER, SWEETROLL),
                       lambda n: inventory.raw_count(n, "sweet rolls"), 5, setup=True)
        ctx.console_on("guest", f"player.additem {SWEETROLL:X} {count}")
        wait_count(ctx, f"the guest has {count} more sweet rolls", "guest", PLAYER, SWEETROLL, before + count, 10)
        return before + count

    def host_saves(self):
        """The guest receives and verifies the save while it plays."""
        ctx = self.ctx
        names = dict(host=ctx.player_record("host")["name"], guest=self.character["name"])
        positions = {who: ctx.player_rests(who) for who in PLAYERS}
        with ctx.guest_receives_save():
            name = solo_save.console_save(ctx, self.files, "host")
        return Saved(name, self.character["key"], self.character["level"], names, positions, self.sweet_rolls)

    def party_plays_on(self, saved):
        """The guest gains a level and two sweet rolls, the clock moves to evening, and the host saves again."""
        self.ctx.moves_past_save(saved.level)
        self._more_sweet_rolls(2)
        solo_save.console_save(self.ctx, self.files, "host")

    def host_loads(self, saved):
        self.joined = load_earlier(self.ctx, saved.name)

    def expect_loaded_from_guests_store(self):
        """The guest already had this save, so the host sends none of it again."""
        check(self.ctx, "the host sent no duplicate payload", self.joined, lambda row: differences(row, dict(payload_bytes=0)))

    def expect_restored(self, saved):
        """Both characters, places and the guest's sweet rolls are the older save's, on both games."""
        ctx = self.ctx
        ctx.party_restored(saved.level)
        check(ctx, "both characters and saved places are back",
              {who: dict(saved=dict(name=saved.names[who]), now=dict(name=ctx.player_record(who).get("name")),
                         at=ctx.my_position(who), position=saved.positions[who]) for who in PLAYERS},
              join.restored_problems)
        until(ctx, "the guest has the saved sweet rolls",
              lambda: dict(guest=ctx.item_count("guest", PLAYER, SWEETROLL), record=guest_record(ctx, SWEETROLL)),
              lambda row: inventory.counts(row, dict.fromkeys(row, saved.sweet_rolls)), 10)


def purchase(ctx, gold, bags):
    """Only the guest pays, and only the guest has what it bought. Returns both purses afterwards."""
    row = until(ctx, "the guest's gold decreases on barter", ctx.carried_gold,
                lambda counts: travel.guest_paid(counts, gold["client"]), 10)
    paid = {"": gold[""], "client": row["guest"]}
    ctx.wait_golds("only the guest paid, once", paid)
    bought = dict(before=bags["guest"], after=ctx.container_items("guest", PLAYER))
    check(ctx, "the guest received the purchase", bought,
          lambda row: [] if travel.purchased(row, GOLD) else [f"paid {gold['client'] - paid['client']} but gained no item"])
    gained = travel.purchased(bought, GOLD)
    check(ctx, "the host did not receive the purchase", {f"{item:X}": ctx.item_count("host", PLAYER, item) for item in gained},
          lambda row: inventory.counts(row, {f"{item:X}": bags["host"].get(item, 0) for item in gained}))
    until(ctx, "the host's record of the guest has each bought item",
          lambda: {f"{item:X}": guest_record(ctx, item) for item in gained},
          lambda row: inventory.counts(row, {f"{item:X}": count for item, count in gained.items()}), 10)
    return paid


def load_earlier(ctx, name):
    """The host loads by name. Returns the guest's timings once it has joined the new world from its own copy."""
    def timing():
        return ctx.join_status("guest").get("timings")

    before = until(ctx, "[guest] last join timings read", timing, travel.reload_timing, 10)
    ctx.console_on("host", f"load {name}")
    until(ctx, "the host's load reaches the guest", timing, lambda row: travel.reload_timing(row, before), 30)
    return until(ctx, "the guest loads the save from its store and rejoins", timing,
                 lambda row: travel.reload_timing(row, before, joined=True), 120)
