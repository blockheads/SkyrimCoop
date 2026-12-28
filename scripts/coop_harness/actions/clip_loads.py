"""Animation clips still loading when the copy that asked for them moves on or goes."""
from contextlib import contextmanager

from ..checks import actors
from ..common import LYDIA
from ..errors import cleanup
from ..evidence import until
from .magic import wait_frames

# After a 45 s hold, Riverwood's copies agreed again 5.4 s after the release, later in a game that draws fewer frames.
CATCH_UP_SECONDS = 60


@contextmanager
def guest_clips_held(ctx, *, at=None):
    """The guest's clip loads stay queued until released. Leaving always lets them run again."""
    try:
        if at:
            ctx.scene(at=f"coc {at}")
        ctx.hold_clip_loads("client")
        yield HeldClips(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()


class HeldClips:
    def __init__(self, ctx):
        self.ctx = ctx
        self.copy = None

    def npc_goes_as_its_copy_turns(self):
        """Lydia turns to walk to the host and is removed once the guest's copy has queued that turn's clips."""
        self.copy = self.ctx.copy_goes_while_turn_loads(LYDIA)

    def expect_no_load_holds_a_dead_lock(self):
        self.ctx.expect_clip_loads_hold_live_locks("client")

    def expect_loads_finish(self):
        """The guest froze here: its loader waited for ever on the deleted copy's lock."""
        ctx = self.ctx
        ctx.hold_clip_loads("client", False)
        until(ctx, "[guest] the deleted copy's turn finishes loading",
              lambda: ctx.queued_clip_loads("client"), lambda loads: actors.turn_finished(loads, self.copy), 60)
        wait_frames(ctx, "guest", "[guest] its game runs on", 60, 10)

    def expect_idles_load(self, seconds=45):
        """Idles queue up behind the held loader. Each keeps its callback, and all finish once it runs. Then every
        copy catches up with its owner: the backlog of each copy's graph replays through Skyrim's file line, one new
        set an update (animation-file-loads.md), measured at 5.4 s after a 45 s hold."""
        ctx = self.ctx
        ctx.expect_instant_callbacks_held("client", seconds=seconds)
        until(ctx, "[guest] its copies catch up with their owners once its file line runs again",
              lambda: ctx.check_desync(known=getattr(ctx, "SCENE_KNOWN", ())), lambda problems: problems,
              CATCH_UP_SECONDS)
