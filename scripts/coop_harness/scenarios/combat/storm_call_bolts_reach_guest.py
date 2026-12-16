"""Storm Call's lightning strikes on both screens, whoever shouts it. The host calls a storm over Riverwood, then the
guest does, and each bolt of one game shows once on the other."""
from ...actions.shouts import open_sky, storm_called_by


# recorded: 20261124-012016-storm-call-bolts-reach-guest.jsonl, 4 calls (scripts/check_scenarios.py)
NAME = "storm-call-bolts-reach-guest"
TAGS = ("combat", "magic", "own-checks", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("general/once:R2", "general/same-on-every-game:R2")
TESTS = ("test_magic_evidence",)


def run(ctx):
    with open_sky(ctx):
        storm_strikes_on_both_games(ctx, "host")
        storm_strikes_on_both_games(ctx, "guest")


def storm_strikes_on_both_games(ctx, shouter):
    with storm_called_by(ctx, shouter) as storm:
        storm.expect_strikes(3)
        storm.passes()
        storm.expect_every_bolt_on_both(3)
