"""A full Unrelenting Force throws the other player down on both games. It gets up alive and walks. The guest shouts
first, then the host."""
from ...actions.unrelenting_force import unrelenting_force


# hand-written: the same shout is judged in both directions
NAME = "fus-ro-dah-guest-hits-host"
TAGS = ("combat", "magic", "physics", "v1")
FIXTURE = "baseline"
REQUIREMENTS = ("party/between-players:R1", "features/magic:R1", "features/physics:R1", "general/same-on-every-game:R1")
TESTS = ("test_combat_evidence",)


def run(ctx):
    shout_throws_player(ctx, shouter="guest", target="host")
    shout_throws_player(ctx, shouter="host", target="guest")


def shout_throws_player(ctx, *, shouter, target):
    with unrelenting_force(ctx, shouter=shouter, target=target) as shout:
        shout.shouts_all_three_words()
        shout.expect_thrown_down()
        shout.expect_up_again()
        shout.target_walks()
