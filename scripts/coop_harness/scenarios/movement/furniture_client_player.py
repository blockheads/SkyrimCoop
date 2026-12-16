"""The guest works at the cooking spit and leaves it. The host sees the same copy sit down to it and get up."""
from ...actions.furniture import CookingSpit


# hand-written: a copy spawned again would already be in its owner's state, so the same one is followed both ways
NAME = "furniture-client-player"
TAGS = ("gate", "movement")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "features/animation:R3")
TESTS = ("test_movement_evidence",)


def run(ctx):
    spit = CookingSpit(ctx, "guest")
    spit.start_cooking()
    spit.expect_both_cooking()
    spit.stop_cooking()
    spit.expect_both_left()
