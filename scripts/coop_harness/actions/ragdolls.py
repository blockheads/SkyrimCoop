"""Bodies that fall on the game running them, followed frame by frame with their copies on the other game."""
from contextlib import contextmanager
import math

from .actors import host_npc
from . import combat as play
from .physics import follow_fall, knock, record_bodies
from ..checks import Missing, bodies
from ..checks.inventory import point
from ..common import FIREBALL, FIREBOLT, INSTANCE, LYDIA, SPELL_GAP, WOLF
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, require_reading, sample, until
from ..objects import RagdollTrace
from ..utilities import log

BANDIT = "0001A765"
BLAST_GAP = 400  # outside the caster's own Fireball
ASIDE = 1200  # from the bandit's spot, past the host: behind every shot, and out of its blast


@contextmanager
def wolf(ctx, killer):
    with wounded_npc(ctx, WOLF, "wolf", killer) as victim:
        yield victim


@contextmanager
def bandit(ctx, killer):
    with wounded_npc(ctx, BANDIT, "bandit", killer) as victim:
        yield victim


@contextmanager
def companions_aside(ctx):
    """The save's own companions stand frozen well behind the host, then rejoin the party on their own."""
    with observing("a place for the companions"):
        host, spot = ctx.my_position(""), ctx.scene_spot()
    away = math.atan2(host[0] - spot[0], host[1] - spot[1])
    companions = [actor["host"] for actor in ctx.nearby_shared()]
    try:
        for index, npc in enumerate(companions):
            reach = ASIDE + 100 * index
            x, y = spot[0] + math.sin(away) * reach, spot[1] + math.cos(away) * reach
            floor = ctx.floor_beneath("", x, y, host[2], span=600)
            if floor is None:
                raise Inconclusive(f"no floor {reach} units behind the bandit's spot for {npc:X}")
            ctx.stage_host_npc(npc, [x, y, floor])
        yield
    finally:
        for npc in companions:
            with cleanup(ctx):
                ctx.freeze("", npc, False)


@contextmanager
def bandit_on_slope(ctx, killer):
    """Ahead of the host, wherever the party stands. Restrained like the others, so its animation runs to its death."""
    with observing("a spot for the bandit"):
        spot = ctx.scene_spot()
    # Both players sent to one spot push each other into the line of fire.
    bearing = 180 if killer == "host" else 140
    with wounded_npc(ctx, BANDIT, "bandit on the slope", killer, spot=spot, bearing=bearing) as victim:
        yield victim


@contextmanager
def wounded_npc(ctx, base, what, killer, *, spot=None, bearing=None):
    """A host NPC one hit from death, with the killer's Fireball aimed at it."""
    with host_npc(ctx, base, restrained=True, goal=spot) as (npc, _, copy):
        victim = Body(ctx, f"{killer} kills {what}", {"": npc, "client": copy}, owner="")
        health = play.measured(ctx.host_npc_health(npc), f"{what} health")
        ctx.console_on("", f"{npc:X}.damageav health {health - 3:.0f}")
        with victim.faced_by(killer, FIREBALL, BLAST_GAP, bearing):
            yield victim


@contextmanager
def other_player(ctx, killer):
    """The other player, one hit from death. A wolf keeps the killer in combat, so the fallen player stays down."""
    survivor, owner = INSTANCE[killer], "client" if killer == "host" else ""
    copy = play.player_copy(ctx, survivor)
    victim = Body(ctx, f"{killer} kills player", {owner: 0x14, survivor: copy}, owner=owner)
    try:
        with play.party_held_in_combat(ctx, survivor):
            play.wound_player(ctx, owner)
            play.copy_near_death(ctx, survivor, copy, 3.5, 5)
            bearing = None
            if killer == "guest":
                # Thrown west, the host hits the hall's wall and can slide into the pit. East is open floor.
                ctx.place_before(owner, play.player_copy(ctx, owner), SPELL_GAP, bearing=90)
                bearing = 270
            # A blast could also kill the wolf.
            with victim.faced_by(killer, FIREBOLT, SPELL_GAP, bearing):
                yield victim
    finally:
        with cleanup(ctx):
            play.wait_down(ctx, owner, "the fallen player stands again", 30, False)
        for game in INSTANCE.values():
            with cleanup(ctx):
                ctx.console_on(game, "player.restoreav health 10000")


@contextmanager
def lydia(ctx):
    with host_npc(ctx, LYDIA) as (npc, _, copy):
        yield Body(ctx, "Lydia knocked down", {"": npc, "client": copy}, owner="")


class Body:
    """One actor: its form on each game, and the game that runs it."""

    def __init__(self, ctx, what, forms, owner):
        self.ctx, self.what, self.forms = ctx, what, forms
        self.owner, self.other = owner, "" if owner else "client"
        self.trace = None

    @property
    def pair(self):
        return self.owner, self.forms[self.owner], self.other, self.forms[self.other]

    @contextmanager
    def faced_by(self, killer, spell, gap, bearing=None):
        ctx, self.killer, self.spell = self.ctx, INSTANCE[killer], spell
        ctx.give_spell(self.killer, spell)
        ctx.place_before(self.killer, self.forms[self.killer], gap, bearing=bearing)
        ctx.draw(self.killer)
        try:
            yield
        finally:
            with cleanup(ctx):
                ctx.sheathe(self.killer)

    @contextmanager
    def recorded(self):
        """Every frame of the body on both games."""
        owner, actor, other, copy = self.pair
        self.trace = RagdollTrace(self.ctx, self.what.replace(" ", "-"),
                                  {owner: {actor: self.what}, other: {copy: f"the copy, {self.what}"}})
        refs = {game: [form] for game, form in self.forms.items()}
        with record_bodies(self.ctx, self.trace.name, refs, self.trace.samples,
                           filename="ragdoll.json") as (self.trace.folder, drain):
            # The game keeps about 30 s of frames. This reader also reports the ones it dropped.
            self.trace.take = drain
            yield

    def struck_down(self):
        self.ctx.cast_spell(self.killer, self.forms[self.killer], self.spell)
        self.trace.take()

    def expect_dead_on_both_games(self):
        owner, actor, other, copy = self.pair
        play.actor_dead(self.ctx, owner, actor, f"{self.what}: dead", 5)
        play.actor_dead(self.ctx, other, copy, f"{self.what}: the copy dies too", 15)
        self.trace.take()

    def expect_lies_the_same(self):
        """Both bodies at rest, bone by bone, with the visible bones near the owner's."""
        self.ctx.ragdoll_lies_as_owner(*self.pair, trace=self.trace)

    def turn_to_host(self, side):
        """Back on the stage, where both games see it, the NPC shows the host its front or its back. The players stand
        clear."""
        ctx, (_, npc, _, copy) = self.ctx, self.pair
        ctx.stage_host_npc(npc, frozen=False)
        ctx.place_before("", npc, 250, bearing=0)
        ctx.place_before("client", copy, 300, bearing=90)
        with require_reading():
            yaw = point(ctx.local_player("").get("rotation"), "host facing")[2] + (math.pi if side == "front" else 0)
        ctx.console_on("", f"{npc:X}.setangle z {math.degrees(yaw) % 360:.3f}")
        until(ctx, "the copy faces the same way before the push",
              lambda: (ctx.actor_snapshot("client", copy).get("placement") or {}).get("rotation"),
              lambda rotation: bodies.faces(rotation, yaw), 5, setup=True)

    def host_pushes(self):
        self.ctx.console_on("", f"player.pushactoraway {self.forms['']:X} 5")

    def expect_goes_down_and_gets_up(self):
        """The copy lies as its owner did a moment earlier, all the way down and up."""
        owner, actor, other, copy = self.pair
        self._expect_knocked(owner, actor, True, 3)
        self._expect_knocked(other, copy, True, 3)
        follow_fall(self.ctx, owner, actor, other, copy)
        self.trace.take()
        self._expect_knocked(owner, actor, False, 20)
        self._expect_knocked(other, copy, False, 3)

    def _expect_knocked(self, game, actor, down, seconds):
        until(self.ctx, f"[{game or 'host'}] {actor:X} {'goes down' if down else 'is up again'}",
              lambda: knock(self.ctx, game, actor), lambda state: bodies.knocked(state, down), seconds)

    def expect_fell_the_same(self):
        """No frame of the copy shakes, strays or comes to rest apart from its owner."""
        row, *_ = self._fall()
        check(self.ctx, f"{self.what}: the copy falls as its owner", row, bodies.trace_problems)

    def expect_fell_and_rose_the_same(self):
        """As a fall, and the copy never spins or snaps and gets up with its owner."""
        trace, (row, owner, copy) = self.trace, self._fall()
        row.update(motion=trace.compare(*self.pair), snaps=trace.copy_snaps(*self.pair),
                   **bodies.skeleton(owner, copy, trace.DELAY_RANGE))
        check(self.ctx, f"{self.what}: the copy falls and gets up as its owner", row,
              lambda r: bodies.trace_problems(r, getup=trace.GETUP_APART, stray=trace.MAX_STRAY))

    def _fall(self):
        trace, (owner, actor, other, copy) = self.trace, self.pair
        row = dict(trace=str(trace.folder))
        try:
            frames = bodies.fall_frames(trace.samples[owner], actor), bodies.fall_frames(trace.samples[other], copy)
        except Missing as error:
            sample(self.ctx, "ragdoll frames", row, gap=str(error))
            raise Inconclusive(f"{trace.folder}: {error}") from error
        log("ragdoll: " + trace.report())
        row.update(bodies.fall(*frames), jitter=trace.beyond_owner(*self.pair))
        return row, *frames
