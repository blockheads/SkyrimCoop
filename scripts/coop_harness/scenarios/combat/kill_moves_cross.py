"""Both players swing a killing blow at each other at once. Either each game starts its own pair before it hears of the
other (crossed), or one game's pair reaches the other first and that swing stays plain (kill-moves R2): whether they
cross is timing. Either way one pair plays out on both games, one player dies, the winner walks off and the loser comes
back."""
from ...actions.duels import armed_players


# hand-written: both swings start before either game hears of the other; a pair that wins the race is R2, not luck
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
