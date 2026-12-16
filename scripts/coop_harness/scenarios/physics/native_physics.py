"""What a player drops, throws or sets down comes to rest the same on both games, and stays there. The guest lifts a
tankard off the inn's table and lets it fall.
"""
from ...actions.carry import tankard_in_the_inn
from ...actions.native_physics import loose_bucket, loose_ladle
from ...registry import Round


# recorded: 20261114-022251-guest_throw_lands_where_thrown.jsonl, 4 calls (scripts/check_scenarios.py)
NAME = "native-physics"
TAGS = ("inventory", "objects", "physics")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("features/physics:R1", "general/same-on-every-game:R1", "general/close-enough:R1", "general/own-game-first:R3", "general/close-enough:R2")
TESTS = ("test_carry_evidence", "test_body_evidence")


def run(ctx):
    tankard = tankard_in_the_inn(ctx)
    tankard.guest_grabs()
    tankard.expect_guest_holds()
    tankard.guest_lifts()
    tankard.expect_lifted()

    tankard.guest_lets_go()
    tankard.expect_falls_on_both_games()
    tankard.expect_same_rest()
    tankard.expect_stays_at_rest()


def throw_and_set_down(ctx):
    """The guest throws a ladle in stride and the host sets a bucket down. The other game shows each at rest there."""
    with loose_ladle(ctx) as ladle:
        ladle.guest_throws_while_walking()
        ladle.expect_smooth_flight()
        ladle.expect_rests_on_both_games()
        ladle.expect_stays_there()

    with loose_bucket(ctx) as bucket:
        bucket.host_sets_down()
        bucket.expect_rests_on_both_games()
        bucket.expect_stays_there()


ROUNDS = (Round("native-physics-throw", throw_and_set_down, "baseline"),)
