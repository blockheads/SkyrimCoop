"""A ladle the guest throws and a bucket the host sets down, each watched on the other game as it lies."""
from contextlib import contextmanager
import time

from .collisions import release
from .held_bucket import grab, shared_bucket
from ..checks import bodies
from ..errors import cleanup
from ..evidence import check, until
from ..pace import PACE, played


@contextmanager
def loose_ladle(ctx):
    """The cell's own ladle, back in its place afterwards."""
    try:
        yield Ladle(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()


@contextmanager
def loose_bucket(ctx):
    with shared_bucket(ctx) as bucket:
        yield Bucket(ctx, bucket)


class LooseItem:
    """An item one player moves. `forms` is its number on each game, `rest` where the mover's came to lie."""

    def __init__(self, ctx, mover, forms=None):
        self.ctx, self.mover, self.forms, self.rest = ctx, mover, forms, None
        self.other = "" if mover else "client"

    def expect_stays_there(self):
        """For ten seconds. A late correction cannot hide a fall on the other game."""
        ctx, watch, start = self.ctx, [], played()
        while played() - start < 10:
            body = ctx.body_of(self.other, self.forms[self.other]) or {}
            watch.append(dict(seconds=played() - start, position=body.get("position"), awake=body.get("awake")))
            PACE.watch(ctx.games)
            time.sleep(0.1)
        placer = (ctx.body_of(self.mover, self.forms[self.mover]) or {}).get("position")
        check(ctx, f"[{self.other or 'host'}] it stays put for ten seconds",
              dict(rest=self.rest, watch=watch, placer=placer), bodies.stayed_put)


class Ladle(LooseItem):
    def __init__(self, ctx):
        super().__init__(ctx, "client")

    def guest_throws_while_walking(self):
        """Grabbed, carried off and let go in stride. The host's follows the hand until then, and falls after."""
        thrown = self.ctx.moves_and_watches("client", how="throw", name="ladle")
        ref = int(thrown["object"], 16)
        self.forms, self.rest, self.snaps = {"": ref, "client": ref}, thrown["rest"], thrown["snaps"]

    def expect_smooth_flight(self):
        check(self.ctx, "[guest] the ladle never jumps after the throw", self.snaps, bodies.no_snaps)

    def expect_rests_on_both_games(self):
        """Both have slept for a while already, so the host's has no more time to correct."""
        check(self.ctx, "[host] the ladle lies where the guest's does", self.ctx.body_of("", self.forms[""]),
              lambda body: bodies.lies_at(body, self.rest, 2))


class Bucket(LooseItem):
    def __init__(self, ctx, forms):
        super().__init__(ctx, "", forms)

    def host_sets_down(self):
        ref = self.forms[""]
        grab(self.ctx, "", ref)
        self.ctx.carry("", ref, [], 1)
        release(self.ctx, "", ref)

    def expect_rests_on_both_games(self):
        ctx = self.ctx
        self.rest = until(ctx, "[host] the bucket rests", lambda: ctx.body_of("", self.forms[""]),
                          bodies.at_rest, 10)["position"]
        until(ctx, "[guest] shows the bucket where it rests", lambda: ctx.body_of("client", self.forms["client"]),
              lambda body: bodies.lies_at(body, self.rest, 5), 5)
