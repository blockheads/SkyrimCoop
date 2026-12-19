"""Belethor's shop with a customer at the counter in each game."""
from contextlib import contextmanager
from time import monotonic

from .inventory import open_menus, wait_count, wait_menu
from .native_quests import guest_speaker
from ..checks import barter as rules, chest, items
from ..checks.barter import Counter, Menu, Purse, Stock
from ..checks.inventory import menu_state
from ..checks.menus import asks_how_many
from ..common import (
    ACTIVATE_KEY, ENTER_KEY, GOLD, IRON_SWORD, ITEM_LISTS, MENU_RIGHT_KEY, QUANTITY_PROMPT, SPEECH_SKILL, SWEETROLL,
    TAB_KEY,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from . import population
from ..utilities import log

STORE = "WhiterunBelethorsGeneralGoods"
VENDOR = 0x1A672  # Belethor
BLADE = "Merchant's Blade"  # a named sword is a stack of its own
MENU = "BarterMenu"
CARD = "_root.Menu_mc.ItemCard_mc."
MENU_LEFT_KEY = 0x1E
CATEGORIES, ITEMS = 1, 2  # InventoryLists.currentState
ROLLS = 4  # added to Belethor's own
REFRESH_SECONDS = 2  # Measured 0.11 to 0.20 seconds for the four post-confirmation checks.


@contextmanager
def belethors_shop(ctx, *, higher_speech):
    """A fresh shop with money for both customers, four sweet rolls and a named sword. Both menus close at the end."""
    shop = stock_shop(ctx, higher_speech)
    try:
        yield shop
    finally:
        for customer in (shop.host, shop.guest):
            with cleanup(ctx):
                customer.close_menu()


def stock_shop(ctx, higher_speech):
    population.fresh(ctx, STORE)
    for game in ("host", "guest"):
        ctx.console_on(game, "player.additem f 500")
    copy = guest_speaker(ctx, VENDOR)
    ctx.console_on(higher_speech, "player.setav speechcraft 100")
    until(ctx, f"the {higher_speech} has the higher Speech",
          lambda: {game: ctx.skill(game, SPEECH_SKILL)[0] for game in ("host", "guest")},
          lambda levels: rules.higher_speech(levels, higher_speech), 5, setup=True)
    carried = ctx.item_count("host", VENDOR, SWEETROLL)
    if type(carried) is not int:
        raise Inconclusive("Cannot read Belethor's carried stock")
    ctx.console_on("host", f"{VENDOR:X}.additem {SWEETROLL:X} {ROLLS}")
    wait_count(ctx, "Belethor carries four extra sweet rolls", "host", VENDOR, SWEETROLL, carried + ROLLS, 10,
               setup=True)
    ctx.player_command("host", {"cmd": "give_item", "item": IRON_SWORD, "name": BLADE, "holder": VENDOR})
    # A second sword could be the one a script takes.
    wait_count(ctx, "Belethor carries one sword", "host", VENDOR, IRON_SWORD, 1, 5, setup=True)
    # A living NPC's copy holds none of the host's stock: the guest's barter menu takes it from the host at open.
    until(ctx, f"[host] Belethor carries {BLADE}", lambda: ctx.item_stacks("host", VENDOR),
          lambda stacks: rules.carries(stacks, IRON_SWORD, BLADE), 5, setup=True)
    return Shop(ctx, copy, carried + ROLLS)


def probe(ctx, game, cmd, **args):
    reply = ctx.game(game).rpc(dict(cmd=cmd, **args)) or {}
    if not reply.get("ok"):
        raise Inconclusive(f"[{game}] {cmd} unavailable ({reply.get('error', 'no answer')})")
    return reply


def counts(*values):
    if any(type(n) is not int for n in values):
        raise Inconclusive(f"Missing or invalid counter reading {values}")
    return values


class Customer:
    def __init__(self, ctx, game, merchant, bearing):
        self.ctx, self.game, self.merchant, self.bearing = ctx, game, merchant, bearing
        self.prices = []
        self.pressed = None

    def open_menu(self):
        ctx = self.ctx
        ctx.place_before(self.game, self.merchant, 120, bearing=self.bearing)
        ctx.player_script_call(self.game, "Actor", "ShowBarterMenu", on=self.merchant)
        wait_menu(ctx, self.game, MENU, True, 12, description=f"[{self.game}] barter opens")
        self.wait_for_panel(CATEGORIES)
        self.enter("Food")

    def browse(self, category):
        """Go back to the categories and into another one."""
        self.ctx.tap_key(self.game, MENU_LEFT_KEY)
        self.wait_for_panel(CATEGORIES)
        self.enter(category)

    def enter(self, category):
        self.ctx.select_entry(self.game, MENU, ITEM_LISTS + ".CategoriesList", category)
        self.ctx.tap_key(self.game, MENU_RIGHT_KEY)
        self.wait_for_panel(ITEMS)

    def wait_for_panel(self, panel):
        until(self.ctx, f"[{self.game}] barter's {'items' if panel == ITEMS else 'categories'} take input",
              lambda: self.ctx.menu_var(self.game, MENU, ITEM_LISTS + ".currentState"),
              lambda state: chest.lists(state, (panel,)), 10)

    def buy_one(self, item):
        return self.trade_one(self.name_of(item))

    def trade_one(self, name):
        """Select a stack, trade one and return the price on its card at the press."""
        ctx = self.ctx
        ctx.select_entry(self.game, MENU, ITEM_LISTS + ".ItemsList", name)
        price = self.offer(name)
        self.pressed = monotonic()
        ctx.tap_key(self.game, ACTIVATE_KEY)
        ctx.held_a_frame(self.game)
        def readable(reply):
            asks_how_many(reply.get("value"))
            return []

        prompt = until(ctx, f"[{self.game}] quantity prompt",
                       lambda: probe(ctx, self.game, "menu_var", menu=MENU, path=QUANTITY_PROMPT), readable, REFRESH_SECONDS)
        if asks_how_many(prompt.get("value")):
            ctx.tap_key(self.game, ENTER_KEY)
        return price

    def name_of(self, item):
        return until(self.ctx, f"[{self.game}] name of {item:X}", lambda: probe(self.ctx, self.game, "form", form=item),
                     rules.named, 5, setup=True)["name"]

    def offer(self, name):
        def card():
            return {key: self.ctx.menu_var(self.game, MENU, f"{CARD}itemInfo.{field}")
                    for key, field in (("card", "name"), ("price", "value"))}

        return until(self.ctx, f"[{self.game}] Skyrim shows the price of {name}", card,
                     lambda row: items.card(row, name), 8)["price"]

    def expect_listed(self, name):
        self.expect_entries(name, 1, 3)

    def expect_not_listed(self, name):
        self.expect_entries(name, 0, 5)

    def expect_entries(self, name, count, seconds):
        def listing():
            return dict(menus=open_menus(self.ctx, self.game), entries=self.ctx.menu_entries(self.game, MENU))

        until(self.ctx, f"[{self.game}] barter lists {name} {count} times", listing,
              lambda row: menu_state(row["menus"], MENU, True) or rules.listed(row["entries"], name, count), seconds)

    def purse(self, item):
        return Purse(*counts(self.ctx.item_count(self.game, 0x14, item), self.ctx.item_count(self.game, 0x14, GOLD)))

    def menu(self):
        flags = probe(self.ctx, self.game, "menu_flags", name=MENU)
        if "flags" in flags and flags["flags"] is None:
            raise self.ctx.failure(f"[{self.game}] barter closed during shopping")
        return Menu(*counts(flags.get("player_gold"), flags.get("merchant_gold")))

    def merchant_stock(self, item):
        row = probe(self.ctx, self.game, "item_count", object=self.merchant, item=item, vendor=True)
        carried, gold, chest, stored, coins = counts(
            *(row.get(key) for key in ("count", "gold", "chest", "stored", "stored_gold")))
        return Stock(Purse(carried, gold), chest, Purse(stored, coins))

    def close_menu(self):
        if MENU in self.ctx.menus(self.game, required=True):
            self.ctx.tap_key(self.game, TAB_KEY)
            wait_menu(self.ctx, self.game, MENU, False, 6, description=f"[{self.game}] barter closes")


class Shop:
    def __init__(self, ctx, copy, rolls):
        self.ctx, self.copy, self.rolls = ctx, copy, rolls
        self.host = Customer(ctx, "host", VENDOR, 270)
        self.guest = Customer(ctx, "guest", copy, 90)
        self.last = None
        self.purchases = 0

    def read(self, item):
        host_menu, guest_menu = self.host.menu(), self.guest.menu()
        host, guest = self.host.purse(item), self.guest.purse(item)
        record = Purse(*counts(*(probe(self.ctx, "host", "guest_item_count", item=held).get("count")
                                 for held in (item, GOLD))))
        return Counter(host, guest, record, self.host.merchant_stock(item), self.guest.merchant_stock(item),
                       host_menu, guest_menu)

    def snapshot(self):
        """Both games agree on the counter, which has not changed since the last purchase."""
        return until(self.ctx, f"Purchase {self.purchases + 1} before pressing Buy", lambda: self.read(SWEETROLL),
                     lambda row: rules.ready(row, self.rolls, self.last), 15)

    def expect_purchase(self, before, *, buyer, item, price):
        self.purchases += 1
        label = f"Purchase {self.purchases} [{buyer.game}]"
        after = until(self.ctx, f"{label} after pressing Buy", lambda: self.read(item),
                      lambda row: rules.purchase(buyer.game, before, row, price), REFRESH_SECONDS)
        paid = before.customer(buyer.game).gold - after.customer(buyer.game).gold
        sample(self.ctx, f"{label} receipt",
               dict(price=price, paid=paid, press_to_agreement_s=monotonic() - buyer.pressed))
        log(f"[{buyer.game}] paid {paid} gold, till {before.stock.gold} -> {after.stock.gold}, "
            f"stock {before.stock.count} -> {after.stock.count}")
        buyer.prices.append(price)
        self.last = after

    def expect_both_menus_open(self):
        for customer in (self.host, self.guest):
            wait_menu(self.ctx, customer.game, MENU, True, REFRESH_SECONDS,
                      description=f"[{customer.game}] barter stays open")

    def expect_lower_price_for(self, customer):
        check(self.ctx, f"the {customer.game}'s higher Speech lowers its price",
              {buyer.game: buyer.prices for buyer in (self.host, self.guest)},
              lambda prices: rules.price_problems(prices, customer.game))

    def script_takes_blade(self):
        """A host script removes the sword while the guest's list shows it."""
        self.ctx.script_call("host", "ObjectReference", "RemoveItem", [{"form": IRON_SWORD}, 1, True, None], on=VENDOR)

    def expect_blade_gone(self):
        wait_count(self.ctx, "[host] Belethor gives up the sword", "host", VENDOR, IRON_SWORD, 0, 5)
