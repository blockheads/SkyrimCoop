"""One player's three-word Unrelenting Force at the other."""
from contextlib import contextmanager

from . import combat as play
from .duels import heal
from .magic import selected, three_words
from ..checks import combat
from ..common import UNRELENTING_FORCE, UNRELENTING_FORCE_THREE, UNRELENTING_FORCE_WORDS
from ..evidence import until


@contextmanager
def unrelenting_force(ctx, *, shouter, target):
    """The shout learned and equipped, the target in the open. What the shouter knew before returns at the end."""
    saved = play.shout_settings(ctx, shouter)
    try:
        copy = play.player_copy(ctx, shouter)
        play.learn_shout(ctx, shouter, UNRELENTING_FORCE, UNRELENTING_FORCE_WORDS)
        heal(ctx)
        play.stage_shout(ctx, shouter, target, copy)
        selected(ctx, shouter, UNRELENTING_FORCE, f"[{shouter}] Unrelenting Force is equipped")
        yield Shout(ctx, shouter, target, copy)
    finally:
        play.restore_force(ctx, shouter, saved)


class Shout:
    def __init__(self, ctx, shouter, target, copy):
        self.ctx, self.shouter, self.target, self.copy = ctx, shouter, target, copy
        self.start = ctx.my_position(target)

    def shouts_all_three_words(self):
        three_words(self.ctx, self.shouter, UNRELENTING_FORCE_THREE, f"[{self.shouter}] casts the three-word shout")

    def expect_thrown_down(self):
        """Down on both games, and moved."""
        play.knock_state(self.ctx, self.target, 0x14, "falls", 5)
        play.knock_state(self.ctx, self.shouter, self.copy, "shows the fall", 5)
        until(self.ctx, f"[{self.target}] is thrown back", lambda: self.ctx.my_position(self.target),
              lambda at: combat.moved(at, self.start, 30, horizontal=True), 5)

    def expect_up_again(self):
        play.knock_state(self.ctx, self.target, 0x14, "gets up alive", 25, lying=False, alive=True)
        play.knock_state(self.ctx, self.shouter, self.copy, "shows it up again", 5, lying=False, alive=True)

    def target_walks(self):
        self.ctx.face(self.target, play.player_copy(self.ctx, self.target))
        play.walk(self.ctx, self.target, f"[{self.target}] walks again", 30)
