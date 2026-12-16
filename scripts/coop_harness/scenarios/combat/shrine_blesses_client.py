"""The host and the guest each pray at a different temple shrine, and each player gets only that shrine's blessing."""
from ...actions.shrines import expect_own_blessing_only, pray, unblessed_party


# hand-written: both shrines' blessings have to be read on both players to show that neither one leaks
NAME = "shrine-blesses-client"
TAGS = ("cells", "magic", "objects", "scripts")
FIXTURE = "baseline"
REQUIREMENTS = ("party/each-players-own:R6", "party/who-the-player-is:R2")
TESTS = ("test_story_evidence",)


def run(ctx):
    with unblessed_party(ctx):
        pray(ctx, "host")
        pray(ctx, "guest")
        expect_own_blessing_only(ctx)
