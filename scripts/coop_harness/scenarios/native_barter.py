"""Check the gold Skyrim's next trade will actually use, without injecting a price."""
from dataclasses import dataclass

from . import native_quests, pickup, population
from ..common import ACTIVATE_KEY, GOLD, ITEM_LISTS, MENU_RIGHT_KEY, SWEETROLL, TAB_KEY

STORE = "WhiterunBelethorsGeneralGoods"
VENDOR = 0x1A672  # Belethor
MENU = "BarterMenu"


@dataclass(frozen=True)
class Purse:
    rolls: int
    gold: int


@dataclass(frozen=True)
class Counter:
    host: Purse
    guest: Purse
    record: Purse
    stock: int
    copy: int
    displayed: int
    till: int

    def agrees(self, who):
        buyer = self.guest if who == "guest" else self.host
        return (self.guest == self.record and self.displayed == buyer.gold and self.stock == self.copy
                and self.till >= 0)

    def bought_one(self, who, before):
        if who == "guest":
            buyer, previous = self.guest, before.guest
            unchanged = self.host == before.host
        else:
            buyer, previous = self.host, before.host
            unchanged = self.guest == before.guest
        price = previous.gold - buyer.gold
        return (self.agrees(who) and unchanged and buyer.rolls == previous.rolls + 1
                and self.stock == before.stock - 1 and price > 0 and self.till == before.till + price)


def read(ctx, who, copy):
    flags = ctx.menu_flags(who, MENU)
    if "merchant_gold" not in flags or "player_gold" not in flags:
        return None
    items = (SWEETROLL, GOLD)
    players = [Purse(*(ctx.item_count(player, 0x14, form) for form in items)) for player in pickup.PLAYERS]
    record = Purse(*(native_quests.guest_record(ctx, form) for form in items))
    stock = ctx.item_count("host", VENDOR, SWEETROLL)
    replica = ctx.item_count("guest", copy, SWEETROLL)
    if stock is None or replica is None or any(None in (p.rolls, p.gold) for p in (*players, record)):
        return None
    return Counter(*players, record, stock, replica, flags["player_gold"], flags["merchant_gold"])


def wait_for_counter(ctx, who, copy, label, check):
    last = None

    def ready():
        nonlocal last
        last = read(ctx, who, copy)
        return last if last and check(last) else None

    result = ctx.wait_for(f"[{who}] {label}", ready, 15, explain=lambda: f"last read {last}, menus {ctx.menus(who)}")
    print(f"[{who}] {label} {result}")
    return result


def buy(ctx, who, copy, name, before):
    ctx.select_entry(who, MENU, ITEM_LISTS + ".ItemsList", name)
    card = "_root.Menu_mc.ItemCard_mc."
    ctx.wait_for(f"[{who}] Skyrim shows a price", lambda:
                 (ctx.menu_var(who, MENU, card + "itemInfo.value") or 0) > 0, 8)
    ctx.tap_key(who, ACTIVATE_KEY)
    ctx.held_a_frame(who)
    if ctx.menu_var(who, MENU, card + "QuantityMenu_mc._visible"):
        ctx.tap_key(who, 0x1C)  # Accept Skyrim's default quantity of one.
    return wait_for_counter(ctx, who, copy, "one purchase, both purses and the updated till",
                            lambda row: row.bought_one(who, before))


def run(ctx):
    """Both players open Belethor's stock. The guest buys twice, the host buys once, then the guest buys again."""
    population.fresh(ctx, STORE)
    for who in pickup.PLAYERS:
        ctx.console_on(who, "player.additem f 500")
    copy = native_quests.guest_speaker(ctx, VENDOR)
    start = ctx.item_count("host", VENDOR, SWEETROLL)
    if start is None:
        raise ctx.failure("Cannot read Belethor's carried stock")
    ctx.console_on("host", f"{VENDOR:X}.additem {SWEETROLL:X} 4")
    stock = start + 4
    ctx.wait_for("Belethor carries four extra sweet rolls", lambda:
                 ctx.item_count("host", VENDOR, SWEETROLL) == stock, 10)
    name = ctx.player_command("host", {"cmd": "form", "form": SWEETROLL})["name"]
    try:
        for who, target, bearing in (("host", VENDOR, 270), ("guest", copy, 90)):
            ctx.place_before(who, target, 120, bearing=bearing)
            ctx.player_script_call(who, "Actor", "ShowBarterMenu", on=target)
            ctx.wait_for(f"[{who}] trade categories", lambda:
                         ctx.menu_var(who, MENU, ITEM_LISTS + ".currentState") == 1, 12)
            ctx.select_entry(who, MENU, ITEM_LISTS + ".CategoriesList", "Food")
            ctx.tap_key(who, MENU_RIGHT_KEY)
            ctx.wait_for(f"[{who}] can select food", lambda:
                         ctx.menu_var(who, MENU, ITEM_LISTS + ".currentState") == 2, 10)
        before = wait_for_counter(ctx, "guest", copy, "both games show the host stock",
                                  lambda row: row.stock == stock and row.agrees("guest"))
        for who in ("guest", "guest", "host", "guest"):
            before = wait_for_counter(ctx, who, copy, "ready for next press",
                                      lambda row: row.agrees(who) and row.till == before.till
                                      and row.host == before.host and row.guest == before.guest
                                      and row.stock == before.stock)
            before = buy(ctx, who, copy, name, before)
    finally:
        for who in pickup.PLAYERS:
            if MENU in ctx.menus(who):
                ctx.tap_key(who, TAB_KEY)
                ctx.wait_for(f"[{who}] barter closes", lambda: MENU not in ctx.menus(who), 6)
