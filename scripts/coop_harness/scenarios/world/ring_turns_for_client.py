"""The guest turns a ring of a claw door through all three symbols, and both games show each turn.

A guest who was away while the host turned the ring sees it turned when it rejoins."""
from ...actions.objects import claw_door_ring


# hand-written: the symbol, the pose and the idle guest script are read after each turn
NAME = "ring-turns-for-client"
TAGS = ("cells", "objects", "scripts", "session", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R1", "general/same-on-every-game:R2", "general/same-on-every-game:R3", "general/arriving-later:R1")
TESTS = ("test_world_evidence",)


def run(ctx):
    with claw_door_ring(ctx) as ring:
        guest_turns_through_every_symbol(ring)
        guest_rejoins_after_the_host_turned_it(ring)


def guest_turns_through_every_symbol(ring):
    for _ in range(3):
        ring.guest_turns()
        ring.expect_next_symbol()
        ring.expect_same_pose()
        ring.expect_guest_script_idle()


def guest_rejoins_after_the_host_turned_it(ring):
    ring.guest_leaves()
    ring.host_turns()
    ring.expect_next_symbol()
    ring.guest_rejoins()
    ring.expect_same_pose(seconds=15)
    # The rejoin loads the host's image, the ring script's state with it: not a run of the guest's own.
    ring.expect_guest_script_as_hosts()
