"""Take All in a fresh QASmoke session, using the real menu and its visible list."""
from ..common import ITEM_LISTS, LISTS_SHOWN, SMALL_CHEST, SWEETROLL, TAB_KEY
from ..utilities import log
from . import menus, pickup


def run(ctx):
    """A guest sees a live edit to an open chest and takes it. The host takes the refill."""
    pickup.connect(ctx)
    request = {"cmd": "holder_status", "object": SMALL_CHEST, "item": SWEETROLL}

    def observe(label, held, carried=None):
        rows = {}

        def matches():
            for who in pickup.PLAYERS:
                row = rows[who] = ctx.player_command(who, request)
                if row["held"] != held:
                    return False
                if carried is not None and (row["carried"] != carried[who] or row["expected"] != carried[who]):
                    return False
            return True

        ctx.wait_for(label, matches, 10, explain=lambda: str(rows))
        log(f"{label} {rows}")

    # This disposable chest also holds soul gems. Measure the sweet rolls independently.
    carried = {}
    for who in pickup.PLAYERS:
        ctx.wait_for(f"[{who}] ready for the chest", lambda who=who: ctx.takes_input(who), 10)
        row = ctx.wait_for(f"[{who}] native bag", lambda who=who: _settled(ctx.player_command(who, request)), 10)
        carried[who] = row["carried"]
    observe("No sweet rolls in the chest", 0, carried)

    def take(taker, amount):
        refill = f"{SMALL_CHEST:X}.additem {SWEETROLL:X} {amount}"
        try:
            if taker == "host":
                ctx.console_on("host", refill)
                observe("Both chests refilled while closed", amount, carried)
            ctx.activate_on(taker, SMALL_CHEST)
            ctx.wait_for(f"[{taker}] chest list visible",
                         lambda: ctx.menu_var(taker, "ContainerMenu", ITEM_LISTS + ".currentState") in LISTS_SHOWN, 8)
            if taker == "guest":
                ctx.console_on("host", refill)
                observe("Both chests updated while the guest reads", amount)
            ctx.wait_for(f"[{taker}] Sweet Roll appears in the list",
                         lambda: menus.listed(ctx, taker, "ContainerMenu", "Sweet Roll"), 8)
            other = "host" if taker == "guest" else "guest"
            if "ContainerMenu" in ctx.menus(other):
                raise ctx.failure(f"[{other}] the other player opened my menu")
            ctx.take_from_open_container(taker)
            carried[taker] += amount
            observe(f"Only the {taker} received {amount} sweet rolls", 0, carried)
        finally:
            if "ContainerMenu" in ctx.menus(taker):
                ctx.tap_key(taker, TAB_KEY)

    take("guest", 3)
    take("host", 2)


def _settled(row):
    return row if type(row["carried"]) is int and row["carried"] == row["expected"] else None
