"""Take All in a fresh QASmoke session, using the real menu and its visible list."""
from ..actions.inventory import chest_list, open_menus
from ..checks import chest, menus as lists
from ..checks.inventory import menu_state, ready
from ..checks.pickup import matches
from ..common import SMALL_CHEST, SWEETROLL, TAB_KEY
from ..errors import cleanup
from ..evidence import check, until
from . import menus, pickup


def run(ctx):
    """The guest takes a live edit, reopens the chest to see the refill and leaves it for the host."""
    pickup.connect(ctx)
    carried = initial_bags(ctx)
    observe(ctx, "No sweet rolls in the chest", 0, carried, check_guest=True, setup=True)
    carried = take(ctx, "guest", 3, carried)
    refill(ctx, 2)
    observe(ctx, "Host refilled the closed chest", 2, carried)
    reopen(ctx, 2)
    take(ctx, "host", 2, carried)


def holder(ctx, who):
    return ctx.player_command(who, {"cmd": "holder_status", "object": SMALL_CHEST, "item": SWEETROLL})


def initial_bags(ctx):
    carried = {}
    for who in pickup.PLAYERS:
        until(ctx, f"[{who}] ready for the chest", lambda: ctx.takes_input(who), ready, 10, setup=True)
        row = until(ctx, f"[{who}] native bag", lambda: holder(ctx, who), chest.settled, 10, setup=True)
        carried[who] = row["carried"]
    return carried


def observe(ctx, label, held, carried=None, *, check_guest=False, setup=False):
    until(ctx, label, lambda: {who: holder(ctx, who) for who in pickup.PLAYERS},
          lambda rows: chest.contents(rows, held, carried, check_guest=check_guest), 10, setup=setup)


def refill(ctx, amount):
    ctx.console_on("host", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} {amount}")


def visible_roll(ctx, who, label):
    def entries():
        count = lists.list_length(ctx.menu_var(who, "ContainerMenu", menus.ITEM_NAMES + ".length"))
        return dict(entries=[ctx.menu_var(who, "ContainerMenu", f"{menus.ITEM_NAMES}.{i}.text") for i in range(count)])

    until(ctx, f"[{who}] {label}", entries, lambda row: lists.list_entry(row, "Sweet Roll", True), 8)


def dismiss(ctx, who):
    if "ContainerMenu" in ctx.menus(who):
        ctx.tap_key(who, TAB_KEY)


def take(ctx, taker, amount, carried):
    try:
        ctx.activate_on(taker, SMALL_CHEST)
        chest_list(ctx, taker, 8)
        if taker == "guest":
            refill(ctx, amount)
            observe(ctx, "Both chests updated while the guest reads", amount, check_guest=True)
        visible_roll(ctx, taker, "Sweet Roll appears in the list")
        other = "host" if taker == "guest" else "guest"
        check(ctx, f"[{other}] no shared container menu", open_menus(ctx, other),
              lambda row: menu_state(row, "ContainerMenu", False))
        ctx.take_from_open_container(taker)
        after = {**carried, taker: carried[taker] + amount}
        observe(ctx, f"Only the {taker} received {amount} sweet rolls", 0, after)
        return after
    finally:
        with cleanup(ctx):
            dismiss(ctx, taker)


def reopen(ctx, amount):
    try:
        ctx.activate_on("guest", SMALL_CHEST)
        visible_roll(ctx, "guest", "refill listed on reopen")
        observe(ctx, "Guest sees the refill on reopen", amount, check_guest=True)
    finally:
        with cleanup(ctx):
            dismiss(ctx, "guest")
    until(ctx, "[guest] closed the chest", lambda: ctx.takes_input("guest"), ready, 5)


def _settled(row):
    return row if matches(chest.settled, row) else None
