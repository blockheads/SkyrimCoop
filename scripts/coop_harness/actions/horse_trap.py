"""A bear trap on the path of the guest's horse. The host's game owns the horse and takes the hit, and the guest's copy shows it."""
import math

from .mounts import look_along, position, way_blocked
from .physics import event_cursors
from .traps import horse_health
from ..checks import rides, traps
from ..common import INSTANCE
from ..errors import Inconclusive
from ..evidence import check, observing, until

BEAR_TRAP = "7144D"  # fires on OnTriggerEnter
LEVEL_HEADING = 210  # the plains are level this way for 1,100 units
AHEAD, PAST, ASIDE = 400, 100, 500


def host_lays_bear_trap_ahead(horse):
    """Face the guest's horse down a clear path, put the trap on it and step the host aside."""
    ctx = horse.ctx
    with observing("the horse's path"):
        feet = rides.position(horse.seen_by("guest"), "horse")
    bearing = LEVEL_HEADING  # a ridden horse curves back to the camera's view, past a trap anywhere else
    if blocked := way_blocked(ctx, "client", feet, bearing, AHEAD + PAST):
        raise Inconclusive(f"the level way is blocked: {blocked}")
    horse.turn("guest", bearing)
    north, east = math.cos(math.radians(bearing)), math.sin(math.radians(bearing))
    spot = [feet[0] + AHEAD * east, feet[1] + AHEAD * north, feet[2]]

    before = event_cursors(ctx)
    ctx.put_player("", spot)
    refs = ctx.place_object(BEAR_TRAP)
    ctx.put_player("", [spot[0] + ASIDE * north, spot[1] - ASIDE * east, spot[2]])

    with observing("the laid trap"):
        laid = dict(spot=spot, trap={who: (ctx.world_state(game, [refs[who]]).get(refs[who]) or {}).get("position")
                                     for who, game in INSTANCE.items()},
                    host_hits=list(traps.hits(ctx.engine_events("", before[""], strict=True)[0], (0x14,))))
    check(ctx, "the bear trap waits on the horse's path in both games", laid,
          lambda row: rides.trap_laid(row, 60), setup=True)
    return BearTrap(ctx, refs, bearing)


class BearTrap:
    def __init__(self, ctx, refs, bearing):
        self.ctx, self.refs, self.bearing = ctx, refs, bearing
        self.owner, self.copy = ctx.resolve("horse", ""), ctx.resolve("horse", "client")
        self.hurt = None
        self.before = check(ctx, "horse health before the trap", horse_health(ctx, "", self.owner),
                            traps.initial_health, setup=True)
        self.since = event_cursors(ctx)

    def guest_rides_over(self):
        """Forward, held until the rider is past the trap. It steers all the way: the horse follows the camera."""
        look_along(self.ctx, "client", self.bearing)
        self.ctx.act("client", {"name": "rides over the bear trap", "ready": ["takes_input"], "buttons": ["forward"],
                                "turn": {"yaw": self.bearing, "rate": 90}, "seconds": 10,
                                "until": [{"far_xy": [0x14, position(self.ctx, "client", riding=True), AHEAD + PAST]}]})

    def expect_horse_hit_once(self):
        self.hurt = until(self.ctx, "[host] the trap hurts the horse once", self.hits, traps.horse_hurt, 5)

    def expect_guest_shows_hit(self):
        """A second hit could still land while the guest's copy catches up."""
        until(self.ctx, "[guest] its copy of the horse shows the hit",
              lambda: dict(copy=horse_health(self.ctx, "client", self.copy), owner=self.hurt["health"]), traps.horse_copy, 5)
        with observing("the horse's hits"):
            final = self.hits()
        check(self.ctx, "the horse took one hit in all", final, traps.horse_hit)

    def hits(self):
        seen = {who: self.ctx.engine_events(game, self.since[game], strict=True)[0] for who, game in INSTANCE.items()}
        return dict(before=self.before, health=horse_health(self.ctx, "", self.owner), trap=self.refs,
                    causes=traps.causes(seen["host"], self.owner) + traps.causes(seen["guest"], self.copy),
                    contacts={who: traps.contacts(events, 6, names=True) for who, events in seen.items()})
