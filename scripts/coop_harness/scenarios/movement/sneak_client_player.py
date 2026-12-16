"""The guest sneaks and stands up again. On the host's screen its copy goes down, stays down and gets up with it."""
from ...actions.stealth import WatchedSneaker, sneaking


# hand-written: the copy has to keep sneaking through its own updates, so it is read for a second of frames
NAME = "sneak-client-player"
TAGS = ("ai", "movement")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/same-on-every-game:R4")
TESTS = ("test_movement_evidence",)


def run(ctx):
    guest = WatchedSneaker(ctx, "guest")
    with sneaking(ctx, "guest"):
        guest.expect_copy_sneaks()
        guest.expect_copy_keeps_sneaking()
    guest.expect_copy_stands()
