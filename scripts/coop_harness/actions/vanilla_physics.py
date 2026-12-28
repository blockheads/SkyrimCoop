"""One lane of loose objects, held to what the same move does in a game with no session (baselines/collisions.json)."""
from contextlib import contextmanager

from ..errors import GameCrash, Inconclusive, TestFailure, cleanup

# The lane to stage for each move, in collisions.TRIALS.
MOVES = {
    "walks into a line": "push_mixed",
    "walks through a tavern floor": "tavern",
    "carries a bucket into a pile": "carry_into_pile",
    "drops a bucket on a pile": "drop_on_pile",
    "drops a cabbage on bottles": "drop_on_bottles",
    "drops a wheel on wheels": "drop_wheel_on_wheels",
    "lets a wheel go over its stack": "pile_carry_release",
}


@contextmanager
def vanilla_lane(ctx):
    """A row that fails does not stop the others. All of them are judged at the end."""
    lane = Lane(ctx)
    try:
        yield lane
    finally:
        with cleanup(ctx):
            ctx.unstage()
    lane.report()


class Lane:
    def __init__(self, ctx):
        self.ctx = ctx
        self.failures = []

    def expect_like_vanilla(self, player, move):
        """Three tries, or six if the first three fail. In the middle one nothing jumps or shakes and things move about as
        far, long and fast as vanilla's. Every object rests within half a metre on both games."""
        try:
            self.ctx.expect_collision_like_vanilla("client" if player == "guest" else "", MOVES[move])
        except GameCrash:
            raise
        except TestFailure as error:
            self.failures.append((f"{player} {move}: {error}", isinstance(error, Inconclusive)))
            self.ctx.FAILING = False

    def report(self):
        if not self.failures:
            return
        message = " || ".join(text for text, _ in self.failures)
        if all(gap for _, gap in self.failures):
            raise Inconclusive(message)
        raise self.ctx.failure(message)
