"""Both players swing a killing blow at each other at once. One dies, the winner walks off on both games and the loser
comes back."""
from ...actions.duels import armed_players


# hand-written: both swings must start before either game hears of the other
NAME = "kill-moves-cross"
TAGS = ("combat", "death", "gate")
FIXTURE = "baseline"
REQUIREMENTS = ("features/kill-moves:R1", "features/kill-moves:R2", "party/between-players:R2", "general/own-game-first:R4")
TESTS = ("test_combat_evidence",)


def run(ctx):
    with armed_players(ctx) as swings:
        swings.both_swing_at_once()
        swings.expect_one_winner()
        swings.winner_walks_away()
        swings.expect_copy_and_skeleton_walk_along()
        swings.expect_loser_back()
