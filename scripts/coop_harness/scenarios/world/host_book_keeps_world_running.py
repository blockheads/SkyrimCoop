"""The world goes on while the host reads, trains, trades, cooks and picks a lock."""
from ...actions.locks import locked_door
from ...actions.menus import cooking, reading, trading, training


# hand-written: measure the running world behind each kind of real menu
NAME = "host-book-keeps-world-running"
TAGS = ("matrix", "menus", "ui", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/time:R2", "features/time:E5", "general/same-on-every-game:R2")
TESTS = ("test_menu_evidence",)


def run(ctx):
    for activity in (reading, training, trading, cooking):
        with activity(ctx, "host") as menu:
            menu.expect_world_runs()
    host_picks_a_lock(ctx)


def host_picks_a_lock(ctx):
    with locked_door(ctx) as door:
        door.expect_locked()
        with door.picking("host") as menu:
            menu.expect_world_runs()
            menu.expect_lock_built()
            menu.pick()
            menu.expect_closed()
        door.expect_unlocked()
