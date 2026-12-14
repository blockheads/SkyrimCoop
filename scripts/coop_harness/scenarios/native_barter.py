"""Keep both menus open as the two customers take turns at Belethor's counter."""
import json
from dataclasses import asdict
from time import monotonic

from . import native_quests, pickup, population
from ..checks.barter import Counter, Menu, Purse, Stock, price_problems, purchase, ready
from ..common import ACTIVATE_KEY, GOLD, ITEM_LISTS, MENU_RIGHT_KEY, SPEECH_SKILL, SWEETROLL, TAB_KEY
from ..errors import Inconclusive, cleanup
from ..utilities import atomic_write, log

STORE = "WhiterunBelethorsGeneralGoods"
VENDOR = 0x1A672  # Belethor
MENU = "BarterMenu"
BUYERS = ("guest", "guest", "host", "guest")
REFRESH_SECONDS = 2  # Measured 0.11 to 0.20 seconds for the four post-confirmation checks.


def run(ctx):
    """Buy four sweet rolls at Skyrim's price without reopening either menu."""
    copy, name, stock = prepare_shop(ctx)
    receipts = []
    try:
        open_food(ctx, "host", VENDOR, 270)
        open_food(ctx, "guest", copy, 90)
        previous = None
        for index, who in enumerate(BUYERS):
            receipt = dict(number=index + 1, buyer=who)
            receipts.append(receipt)
            before = wait_for_counter(ctx, copy, receipt, "before", lambda row: ready(row, stock, previous))
            price, pressed = buy_one(ctx, who, name, receipt)
            after = wait_for_counter(ctx, copy, receipt, "after", lambda row: purchase(who, before, row, price))
            receipt["press_to_agreement_s"] = monotonic() - pressed
            receipt["paid"] = before.customer(who).gold - after.customer(who).gold
            log(f"[{who}] paid {receipt['paid']} gold, till {before.stock.gold} -> {after.stock.gold}, "
                f"stock {before.stock.rolls} -> {after.stock.rolls}")
            previous = after
        if issues := price_problems(receipts):
            raise ctx.failure(" | ".join(issues))
    finally:
        with cleanup(ctx):
            atomic_write(ctx.run_dir / "purchases.json", json.dumps(receipts, indent=2) + "\n")
        for who in pickup.PLAYERS:
            with cleanup(ctx):
                close_menu(ctx, who)


def prepare_shop(ctx):
    population.fresh(ctx, STORE)
    for who in pickup.PLAYERS:
        ctx.console_on(who, "player.additem f 500")
    copy = native_quests.guest_speaker(ctx, VENDOR)
    ctx.console_on("host", "player.setav speechcraft 100")
    ctx.wait_for("customers have different Speech", lambda:
                 ctx.skill("host", SPEECH_SKILL)[0] > ctx.skill("guest", SPEECH_SKILL)[0], 5)
    start = ctx.item_count("host", VENDOR, SWEETROLL)
    if start is None:
        raise Inconclusive("Cannot read Belethor's carried stock")
    ctx.console_on("host", f"{VENDOR:X}.additem {SWEETROLL:X} {len(BUYERS)}")
    stock = start + len(BUYERS)
    ctx.wait_for("Belethor carries four extra sweet rolls", lambda:
                 ctx.item_count("host", VENDOR, SWEETROLL) == stock, 10)
    name = ctx.player_command("host", {"cmd": "form", "form": SWEETROLL})["name"]
    return copy, name, stock


def open_food(ctx, who, vendor, bearing):
    ctx.place_before(who, vendor, 120, bearing=bearing)
    ctx.player_script_call(who, "Actor", "ShowBarterMenu", on=vendor)
    ctx.wait_for(f"[{who}] trade categories", lambda:
                 ctx.menu_var(who, MENU, ITEM_LISTS + ".currentState") == 1, 12)
    ctx.select_entry(who, MENU, ITEM_LISTS + ".CategoriesList", "Food")
    ctx.tap_key(who, MENU_RIGHT_KEY)
    ctx.wait_for(f"[{who}] can select food", lambda:
                 ctx.menu_var(who, MENU, ITEM_LISTS + ".currentState") == 2, 10)


def buy_one(ctx, who, name, receipt):
    ctx.select_entry(who, MENU, ITEM_LISTS + ".ItemsList", name)
    card = "_root.Menu_mc.ItemCard_mc."

    def offer():
        if name not in str(ctx.menu_var(who, MENU, card + "itemInfo.name") or ""):
            return None
        price = ctx.menu_var(who, MENU, card + "itemInfo.value")
        return price if type(price) in (int, float) and price > 0 else None

    price = ctx.wait_for(f"[{who}] Skyrim shows the price of {name}", offer, 8)
    receipt["price"] = price
    pressed = monotonic()
    ctx.tap_key(who, ACTIVATE_KEY)
    receipt["pressed"] = True
    ctx.held_a_frame(who)
    receipt["quantity_prompt"] = bool(ctx.menu_var(who, MENU, card + "QuantityMenu_mc._visible"))
    if receipt["quantity_prompt"]:
        ctx.tap_key(who, 0x1C)
    return price, pressed


def counts(*values):
    if any(type(n) is not int for n in values):
        raise Inconclusive(f"Missing or invalid counter reading {values}")
    return values


def probe(ctx, who, cmd, **args):
    reply = ctx.game(who).rpc(dict(cmd=cmd, **args)) or {}
    if not reply.get("ok"):
        raise Inconclusive(f"[{who}] {cmd} unavailable ({reply.get('error', 'no answer')})")
    return reply


def vendor(ctx, who, merchant):
    row = probe(ctx, who, "item_count", object=merchant, item=SWEETROLL, vendor=True)
    rolls, gold, chest, stock, coins = counts(*(row.get(k) for k in ("count", "gold", "chest", "stored", "stored_gold")))
    carried, stored = Purse(rolls, gold), Purse(stock, coins)
    return Stock(carried, chest, stored)


def menu(ctx, who):
    flags = probe(ctx, who, "menu_flags", name=MENU)
    if "flags" in flags and flags["flags"] is None:
        raise ctx.failure(f"[{who}] barter closed during shopping")
    return Menu(*counts(flags.get("player_gold"), flags.get("merchant_gold")))


def read(ctx, copy):
    def player(who):
        return Purse(*counts(ctx.item_count(who, 0x14, SWEETROLL), ctx.item_count(who, 0x14, GOLD)))

    def recorded(item):
        return probe(ctx, "host", "guest_item_count", item=item).get("count")

    host_menu, guest_menu = menu(ctx, "host"), menu(ctx, "guest")
    host, guest = player("host"), player("guest")
    record = Purse(*counts(recorded(SWEETROLL), recorded(GOLD)))
    return Counter(host, guest, record, vendor(ctx, "host", VENDOR), vendor(ctx, "guest", copy), host_menu, guest_menu)


def wait_for_counter(ctx, copy, receipt, phase, check):
    """Keep the reading that produced the differences. Never buy again while waiting."""
    label = f"Purchase {receipt['number']} [{receipt['buyer']}] {phase} pressing Buy"
    sample = receipt[phase] = {}
    timeout = REFRESH_SECONDS if phase == "after" else 15
    start = monotonic()

    def observed():
        sample["ended_in_gap"] = True
        try:
            row = read(ctx, copy)
        except Inconclusive as missing:
            sample["last_gap"] = str(missing)
            return None
        seconds = monotonic() - start
        if seconds > timeout:
            sample["last_gap"] = f"counter reply at {seconds:.2f}s exceeded {timeout}s"
            return None
        sample["ended_in_gap"] = False
        sample["seconds"] = seconds
        sample["reading"] = asdict(row)
        sample["differences"] = check(row)
        return None if sample["differences"] else row

    def explain():
        if sample["ended_in_gap"]:
            detail = f"{label}, {sample['last_gap']}"
            if prior := sample.get("differences"):
                detail += ", earlier reading: " + " | ".join(prior)
            raise Inconclusive(detail)
        return " | ".join(sample["differences"])

    return ctx.wait_for(label, observed, timeout, explain=explain)


def close_menu(ctx, who):
    if MENU in ctx.menus(who):
        ctx.tap_key(who, TAB_KEY)
        ctx.wait_for(f"[{who}] barter closes", lambda: MENU not in ctx.menus(who), 6)
