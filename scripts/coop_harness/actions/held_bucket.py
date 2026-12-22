"""A bucket both games show, and a player who swings and presses it against Lydia."""
from contextlib import contextmanager
import math
import time

from .physics import GAMES, place_before, player_position, ref_row
from ..checks import Missing, bodies
from ..comparisons import first_body, near
from ..common import FORM_DELETED, LYDIA
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

BUCKET = 0x747FB
CAPSULE_TOP = 128  # the character controller's capsule over the feet (physics.md, "What stops a held body")
INTO_CAPSULE = 15  # a held bucket's centre this near Lydia's axis, under her capsule's top, is inside her
PRESS_SECONDS = 30
ON_FLOOR = 30  # a bucket at rest has its centre this near the floor; ctx.place drops it from 100 up


@contextmanager
def shared_bucket(ctx):
    """A new bucket at rest clear of the host's feet: its form on each game."""
    before = {game: set(ctx.world_state(game)) for game in GAMES}
    ctx.console_on("", f"player.placeatme {BUCKET:08X} 1")

    def new_bucket():
        return next((dict(id=i, position=r["position"]) for i, r in ctx.world_state("").items()
                     if i not in before[""] and r["base"] == BUCKET and first_body(r)), None)

    ref = until(ctx, "[host] bucket is in the world", new_bucket, bodies.located, 5, setup=True)["id"]
    try:
        home, stage = ctx.load_home("")["position"], ctx.stage_spot()
        spot = [(home[0] + stage[0]) / 2, (home[1] + stage[1]) / 2, home[2]]
        ctx.place("", f"{ref:X}", spot, ref_row(ctx, "", ref)["position"])
        until(ctx, f"[host] bucket rests near {spot}", dropping(ctx, ref, spot[2]),
              lambda body: bodies.asleep(body) + on_floor(body, spot[2]), 15, setup=True)
        yield {"": ref, "client": guest_bucket(ctx, ref)}
    finally:
        for game in GAMES:
            with cleanup(ctx):
                if ctx.local_player(game).get("grabbed"):
                    ctx.tap(game, "activate")
        # The console deletes a created item in the game that typed the line alone (bugs.md): each game deletes its own.
        for game in GAMES:
            with cleanup(ctx):
                for made, row in ctx.world_state(game).items():
                    if made not in before[game] and row["base"] == BUCKET and not row["flags"] & FORM_DELETED:
                        for line in ("disable", "markfordelete"):
                            ctx.console_on(game, f"{made:X}.{line}")


def on_floor(body, floor):
    if (height := body["position"][2] - floor) > ON_FLOOR:
        return [f"bucket {height:.1f} units over the floor"]
    return []


def dropping(ctx, ref, floor):
    """Reads the bucket, waking it each second it sleeps in the air: a setpos on a sleeping body leaves it hanging
    (20261221-225106, collisions.dropping)."""
    woken = [time.monotonic()]

    def read():
        body = ctx.body_of("", ref)
        if body and body.get("awake") is False and on_floor(body, floor) and time.monotonic() > woken[0] + 1:
            ctx.player_command("", {"cmd": "wake", "ref": ref})
            woken[0] = time.monotonic()
        return body
    return read


def guest_bucket(ctx, ref):
    """The guest's number for it, by where it rests."""
    def twin(row):
        return next((i for i, at in row["candidates"].items() if near(at, row["at"], 10)), None)

    def read():
        return dict(at=ref_row(ctx, "", ref)["position"],
                    candidates={i: r["position"] for i, r in ctx.world_state("client").items()
                                if r["base"] == BUCKET and first_body(r)})

    return twin(until(ctx, "[guest] shows the host's bucket where it rests", read,
                      lambda row: [] if twin(row) else [f"no bucket near {row['at']}"], 10))


def grab(ctx, game, ref):
    place_before(ctx, game, ref, 90)
    ctx.face(game, ref)
    ctx.grab(game, ref)


@contextmanager
def lydia_and_bucket(ctx, player):
    """Lydia held still on the stage, and a bucket for `player`."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        with shared_bucket(ctx) as bucket:
            yield HeldBucket(ctx, player, bucket, {"": npc, "client": copy})
    finally:
        with cleanup(ctx):
            ctx.console_on(player, "player.setangle x 0")
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


class HeldBucket:
    def __init__(self, ctx, player, bucket, lydia):
        self.ctx, self.player, self.forms, self.lydia = ctx, player, bucket, lydia
        self.game = "client" if player == "guest" else ""
        self.other = "" if self.game else "client"
        self.bucket = bucket[self.game]
        self.holding = [{"holding": self.bucket}]
        self.against_lydia = [{"name": "off", "distance_xy": [self.bucket, lydia[self.game]]},
                              {"name": "over", "z_between": [self.bucket, lydia[self.game]]}]
        self.swing = self.pressed = self.shown = None

    def lift_to_chest_height(self):
        grab(self.ctx, self.game, self.bucket)
        self.ctx.turn_to(self.game, pitch=10, rate=30, keep=self.holding, name="lifts the bucket to chest height")

    def carry_about(self):
        for way in ("forward", "back"):
            self.ctx.carry(self.game, self.bucket, [way], 1.5)

    def bring_lydia_beside_it(self):
        """As far from the player as the bucket, 50 degrees round."""
        ctx = self.ctx
        me = player_position(ctx, self.game)
        try:
            held = bodies.position(ctx.body_of(self.game, self.bucket), f"[{self.player}] bucket")
        except Missing as error:
            raise Inconclusive(str(error)) from error
        reach = math.dist(me[:2], held[:2])
        self.yaw = math.degrees(math.atan2(held[0] - me[0], held[1] - me[1]))
        side = math.radians(self.yaw + 50)
        spot = [me[0] + reach * math.sin(side), me[1] + reach * math.cos(side), me[2]]
        ctx.player_command("", {"cmd": "move_actor", "actor": self.lydia[""], "position": spot})
        until(ctx, f"[host] Lydia stands at {spot}", lambda: ctx.host_npc_state(self.lydia[""]).get("position"),
              lambda at: bodies.stood(at, spot, 10), 5, setup=True)
        until(ctx, f"[guest] Lydia stands at {spot}",
              lambda: ctx.actors_on("client").get(str(self.lydia["client"]), {}).get("actual"),
              lambda at: bodies.stood(at, spot, 10), 5, setup=True)

    def swing_past_lydia(self):
        self._swing(79.5)

    def swing_into_lydia(self):
        self._swing(50)

    def _swing(self, degrees):
        self.swing = self.ctx.act(self.game, {
            "name": "swings the bucket into her", "ready": ["takes_input"],
            "turn": {"yaw": self.yaw + degrees, "rate": 30}, "until": ["aimed"], "keep": self.holding,
            "watch": self.against_lydia, "series": True, "seconds": 10}, expect=None)
        check(self.ctx, f"[{self.player}] keeps the bucket through the swing", outcome(self.swing), bodies.action_done)

    def hold_against_lydia(self):
        """For 30 s, while the other game watches its own bucket."""
        both = self.ctx.act_both({
            self.game: {"name": f"holds the bucket against her for {PRESS_SECONDS} s", "ready": ["takes_input"],
                        "until": [{"for": PRESS_SECONDS}], "keep": self.holding, "series": True,
                        "seconds": PRESS_SECONDS + 2, "watch": [*self.against_lydia, {"name": "z", "z": self.bucket}]},
            self.other: {"name": "watches its bucket", "until": [{"for": PRESS_SECONDS}], "series": True,
                         "seconds": PRESS_SECONDS + 2, "watch": [{"name": "z", "z": self.forms[self.other]}],
                         "allow_menus": True}}, expect=None)
        self.pressed, self.shown = both[self.game], both[self.other]
        check(self.ctx, f"[{self.player}] keeps the bucket against Lydia while watched",
              dict(host=outcome(both[""]), guest=outcome(both["client"])), bodies.exclusive)

    def expect_stays_outside_lydia(self):
        """In every frame. The other game's bucket never falls out of the hand either."""
        measured = bodies.swing_measurements(self.swing, self.pressed, self.shown, CAPSULE_TOP)
        check(self.ctx, f"[{self.player}] bucket stays outside Lydia and in hand", measured,
              lambda row: bodies.outside_capsule(row, INTO_CAPSULE))


def outcome(action):
    """How it ended, without its samples."""
    return {k: v for k, v in action.items() if k != "series"} if isinstance(action, dict) else None
