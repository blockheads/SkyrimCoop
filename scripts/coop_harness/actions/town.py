"""Whiterun's market, busy with the host's NPCs."""
from contextlib import contextmanager

from .physics import place_before, player_position
from ..checks import bodies, recorded
from ..checks.session import differences
from ..common import DOOR_CLOSED, POSITION_TOLERANCE
from ..comparisons import reference_differences
from ..errors import cleanup
from ..evidence import check, sample, until

AELA, DOG = 0x1A697, "109487"
BESIDE_GUEST = [19786, -7458, -3640]
FRONT_GATE = 0x1A704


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

    def watch_front_gate_close(self):
        """NPCs use the gate. Its doors stop animating out of sight of the market."""
        ctx = self.ctx
        bearings = {"host": 225, "guest": 210}
        market = {who: player_position(ctx, who) for who in bearings}

        def read():
            return {who: ctx.world_state(who, [FRONT_GATE]).get(FRONT_GATE) for who in bearings}

        sample(ctx, "Whiterun gate from the market", read())
        try:
            for who, bearing in bearings.items():
                place_before(ctx, who, FRONT_GATE, 410, bearing=bearing)
            until(ctx, "both players see the same closed Whiterun gate", read,
                  lambda rows: bodies.closed_gate(rows, DOOR_CLOSED, reference_differences), 5)
        finally:
            for who, at in market.items():
                with cleanup(ctx):
                    ctx.player_command(who, {"cmd": "place", "position": at})
        for who, at in market.items():
            check(ctx, f"[{who}] back at the market", ctx.player_rests(who),
                  lambda row: bodies.nearby(row, at, POSITION_TOLERANCE), setup=True)
