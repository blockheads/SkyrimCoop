"""The host swings from a saddle it shares with the guest. The blows land on the wolf beside them."""
from contextlib import contextmanager
from time import monotonic

from .mounts import player_copy, world
from ..checks import combat, rides
from ..checks.inventory import equals
from ..common import IRON_SWORD, WOLF
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..objects import AnimTrace

WOLF_RIGHT, WOLF_AHEAD = 95, 55
LAST_BLOW_SECONDS = 3  # the last blow's delivery to the guest's game


@contextmanager
def wolf_beside_riders(horse):
    """A frozen wolf in reach of the host's right swing, and the host's sword drawn."""
    ctx = horse.ctx
    wolf = ctx.spawn_beside_host(WOLF)
    ctx.staged().append(("npc", wolf))
    ctx.name_handle("wolf", {"host": wolf})
    try:
        # The guest's copy shares the host's x, y, so the attack cone (47297) puts it 180 degrees off the heading.
        # Facing south it is the right swing's best target, ahead of this wolf.
        ctx.console_on("", f"{ctx.resolve('horse', ''):08X}.setangle z 180")
        ctx.npc_beside_rider("", "wolf", "horse", right=WOLF_RIGHT, ahead=WOLF_AHEAD)
        ctx.console_on("", f"{wolf:08X}.modav health 2000")
        ctx.equip_weapon("", IRON_SWORD)
        ctx.draw("")
        yield SaddleFight(ctx, wolf)
    finally:
        with cleanup(ctx):
            ctx.console_on("client", "player.restoreav health 10000")


class SaddleFight:
    def __init__(self, ctx, wolf):
        self.ctx, self.wolf = ctx, wolf
        self.wolf_before = ctx.host_npc_health(wolf)
        self.guest_before = None

    def host_swings(self, count):
        for _ in range(count):
            self.ctx.attack("")
            check(self.ctx, "the host's swing passes through the guest", self.guest(), rides.blow_passed)

    @contextmanager
    def guest_untouched(self):
        """Both games record the guest from before the first swing until the last one's blow would have arrived."""
        ctx = self.ctx
        self.guest_before = ctx.player_health("client")
        copy = player_copy(world(ctx, ""))
        if copy is None:
            raise Inconclusive("[host] no copy of the guest to watch")
        watched = {"client": {0x14: "guest"}, "": {copy: "guest copy"}}
        with AnimTrace(ctx, "riders-swing", watched, video=False) as trace:
            yield
            until(ctx, "[host] the last swing is over", lambda: ctx.graph_bools("", "IsAttacking")["IsAttacking"],
                  lambda swinging: equals(swinging, False, "attacking"), 3)
            self.watch_last_blow()
            trace.take()
        played = {who: dict(entries=0, events=[]) for who in ("guest", "guest copy")}
        for entry in trace.entries:
            if row := played.get(entry["who"]):
                row["entries"] += 1
                if entry["kind"] == "graph":
                    row["events"].append(entry.get("event"))
        check(ctx, "neither game shows the guest react to a blow", played, rides.no_reaction)

    def watch_last_blow(self):
        ended = monotonic()

        def untouched():
            row = dict(self.guest(), seconds=monotonic() - ended)
            if problems := rides.blow_passed(row):
                sample(self.ctx, "the guest after the last swing", row, problems)
                raise self.ctx.failure("the host's swing reached its passenger: " + " | ".join(problems))
            return row

        until(self.ctx, "the guest stays untouched after the last swing", untouched,
              lambda row: combat.elapsed(row["seconds"], LAST_BLOW_SECONDS), LAST_BLOW_SECONDS + 2)

    def guest(self):
        return dict(before=self.guest_before, health=self.ctx.player_health("client"),
                    synced=self.ctx.graph_bools("", "bIsSynced")["bIsSynced"])

    def expect_wolf_hurt(self):
        """Each blow takes about 7, so at least three of the four landed on the wolf."""
        until(self.ctx, "[host] the wolf took the swings", lambda: self.ctx.host_npc_health(self.wolf),
              lambda health: combat.hit(health, self.wolf_before, 18), 3)

    def leave_guest_nearly_dead(self):
        """At 3 health Skyrim would pick the guest for a kill move."""
        health = check(self.ctx, "guest health", self.ctx.player_health("client"),
                       lambda value: [] if combat.number(value, "health") > 3 else ["already at 3"], setup=True)
        self.ctx.console_on("client", f"player.damageav health {health - 3:.6f}")
        until(self.ctx, "[guest] at 3 health", lambda: self.ctx.player_health("client"),
              lambda value: combat.nearly_dead(value, 3.5), 5, setup=True)

    def expect_guest_alive(self):
        check(self.ctx, "[guest] alive and still on the horse", self.ctx.player_snapshot("client"), rides.alive_aboard)
