"""Whiterun's market, busy with the host's NPCs."""
from contextlib import contextmanager
import math

from .magic import reading
from .physics import player_position
from ..checks import bodies, recorded
from ..checks.session import differences, field
from ..common import DOOR_CLOSED, DOOR_MOVING, FORM_TYPE_NAMES, POSITION_TOLERANCE
from ..comparisons import reference_differences
from ..errors import cleanup
from ..evidence import check, require_reading, sample, until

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
        check(ctx, "[guest] Aela stands beside the guest", ctx.actor_place("guest", AELA),
              lambda row: bodies.nearby(row.get("position"), BESIDE_GUEST, POSITION_TOLERANCE), setup=True)

    def guest_rejoins(self):
        self.ctx.disconnect_client()
        self.ctx.rejoin_client()

    def watch_city_doors_close(self):
        """Visit the front gate and any other load door left swinging out of sight of the market."""
        ctx = self.ctx
        market = {who: player_position(ctx, who) for who in ("host", "guest")}
        worlds = {who: ctx.world_state(who) for who in market}
        doors = {FRONT_GATE: (410, 225)}
        for who, world in worlds.items():
            for form, ref in world.items():
                if (form in doors or FORM_TYPE_NAMES.get(ref.get("type")) != "DOOR"
                        or ref.get("open_state") not in DOOR_MOVING):
                    continue
                with require_reading():
                    linked = field(reading(ctx, who, "door_lock", object=form), "linked", int)
                if linked:
                    doors[form] = (260, (180 + math.degrees(ref["rotation"][2])) % 360)
        try:
            for door, (gap, bearing) in doors.items():
                sample(ctx, f"Whiterun door {door:X} from the market",
                       {who: world.get(door) for who, world in worlds.items()})
                ctx.place_before("host", door, gap, bearing=bearing)
                ctx.place_before("guest", door, gap, bearing=(bearing - 15) % 360)
                until(ctx, f"both players see the same closed Whiterun door {door:X}",
                      lambda: {who: ctx.world_state(who, [door]).get(door) for who in market},
                      lambda rows: bodies.closed_gate(rows, DOOR_CLOSED) or [
                          f"{field} {text}" for field, text in reference_differences(rows["host"], rows["guest"]).items()], 5)
        finally:
            for who, at in market.items():
                with cleanup(ctx):
                    ctx.player_command(who, {"cmd": "place", "position": at})
        for who, at in market.items():
            check(ctx, f"[{who}] back at the market", ctx.player_rests(who),
                  lambda row: bodies.nearby(row, at, POSITION_TOLERANCE), setup=True)
