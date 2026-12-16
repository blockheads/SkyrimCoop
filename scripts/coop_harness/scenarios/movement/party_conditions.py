"""Lydia's package asks how far the player is. In range of either player she has one near, and only when both are away
has she none."""
from ...actions.party_conditions import lydia_in_riverwood


# hand-written: the installed package's own conditions are run, at distances no recorded walk would repeat
NAME = "party-conditions"
TAGS = ("ai", "scripts")
FIXTURE = "loaded"
CELL = "Riverwood"
REQUIREMENTS = ("party/who-the-player-is:R3",)
TESTS = ("test_live_oracles",)


def run(ctx):
    lydia = lydia_in_riverwood(ctx)
    lydia.put_player("host", distance=1100)
    lydia.expect_near("guest")

    lydia.put_player("guest", distance=1250)
    lydia.expect_nobody_near()

    lydia.put_player("host", distance=100)
    lydia.expect_near("host")
