"""Whiterun's market, busy with the host's NPCs."""
from contextlib import contextmanager

from ..checks import recorded
from ..checks.session import differences
from ..errors import cleanup
from ..evidence import check, sample

AELA, DOG = 0x1A697, "109487"
BESIDE_GUEST = [19786, -7458, -3640]


@contextmanager
def whiterun_market(ctx):
    try:
        ctx.scene(at="coc WhiterunOrigin", pin=False)
        yield Market(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()


class Market:
    def __init__(self, ctx):
        self.ctx = ctx

    @contextmanager
    def clock_stopped(self):
        """Nobody's schedule ends during a long watch."""
        self.ctx.pin_world()
        try:
            yield
        finally:
            with cleanup(self.ctx):
                self.ctx.unpin_world()

    def bring_a_dog(self):
        """A creature's graph beside the townspeople's. It wanders as it likes."""
        self.ctx.stage({"npcs": [{"name": "dog", "base": DOG, "frozen": False}]})

    def expect_copies_follow_graphs(self, seconds=120, copies=10):
        """The dog and at least that many copies match their owners at nine updates in ten."""
        ctx = self.ctx
        watched = ctx.graph_stream_check(seconds)
        dog = ctx.resolve("dog", "host")
        check(ctx, f"copies follow their owners' graphs for {seconds} s", watched,
              lambda row: recorded.stream(row, dog, copies, seconds))

    def expect_only_host_npcs(self, seconds):
        """No NPC runs on the guest's own game at any moment of that time."""
        self.ctx.expect_no_guest_npcs(seconds)

    def aela_walks_up_on_guest_alone(self):
        """As the guest's own AI once walked her here, while on the host she is at home in Jorrvaskr."""
        ctx = self.ctx
        check(ctx, "[host] does not show Aela", ctx.actor_place("host", AELA),
              lambda row: differences(row, dict(has_3d=False)), setup=True)
        ctx.player_command("guest", {"cmd": "move_actor", "actor": AELA, "position": BESIDE_GUEST})
        sample(ctx, "[guest] Aela after the move", ctx.actor_place("guest", AELA))

    def guest_rejoins(self):
        self.ctx.disconnect_client()
        self.ctx.rejoin_client()
