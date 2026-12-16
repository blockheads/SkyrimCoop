"""A player who dies with its sword drawn keeps it, watches the other player and comes back beside it ten seconds later
with everything it had. Its game never reloads. The guest dies first, then the host."""
from ...actions.fallen import falling_player


# hand-written: the death is a console kill, so only the dying and the return are judged
NAME = "death-spectate-guest"
TAGS = ("combat", "death", "input", "values")
FIXTURE = "baseline"
REQUIREMENTS = ("features/death:R1", "features/death:R2", "features/spectating:R1", "features/spectating:R2", "features/spectating:R4", "features/respawn:R1", "features/respawn:R2", "party/the-partys:R7")
TESTS = ("test_combat_evidence",)


def run(ctx):
    dies_watches_and_returns(ctx, "guest")
    dies_watches_and_returns(ctx, "host")


def dies_watches_and_returns(ctx, who):
    with falling_player(ctx, who) as player:
        player.draws_sword()
        player.is_killed()
        player.expect_sword_kept()
        player.expect_countdown_shown()

        player.expect_watching()
        player.presses_view_and_cycle_keys()
        player.expect_watching()

        player.expect_no_reload()
        player.expect_same_body()
        player.expect_back()

        player.expect_in_control()
        player.expect_belongings_back()
        player.walks()
        player.swings_sword()
