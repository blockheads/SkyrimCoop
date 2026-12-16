"""Whatever the host changes in the cell, the guest sees: things hidden, shown, moved, turned, resized, locked, opened,
filled or owned, and a new one. Each is put back, and the two games end with the same cell.
"""
from ...actions.world_changes import shared_world


# hand-written: each kind of change comes from the host's console and is undone before the next
NAME = "world-changes-reach-guest"
TAGS = ("inventory", "matrix", "objects", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/same-on-every-game:R2")
TESTS = ("test_body_evidence",)

CHANGES = ("disable", "enable", "move", "rotate", "scale", "lock", "open", "add items", "own")


def run(ctx):
    with shared_world(ctx) as world:
        world.expect_same("before any change")
        for change in CHANGES:
            world.expect_reaches_guest(change)
        world.expect_new_object_reaches_guest()
        world.expect_same("after putting everything back")
