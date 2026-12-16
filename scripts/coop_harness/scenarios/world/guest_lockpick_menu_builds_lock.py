"""The guest picks a locked door. The lock and pick appear in its menu and the door unlocks for both players."""
from ...actions.locks import locked_door


# recorded: 20261122-212415-guest-lockpick-menu-builds-lock.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = "guest-lockpick-menu-builds-lock"
TAGS = ("gate", "menus", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/time:E5", "general/own-game-first:R3", "general/same-on-every-game:R2")
TESTS = ("test_menu_evidence",)


def run(ctx):
    with locked_door(ctx) as door:
        door.expect_locked()
        with door.picking("guest") as menu:
            menu.expect_lock_built()
            menu.pick()
            menu.expect_closed()
        door.expect_unlocked()
