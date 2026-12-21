"""One NPC of the host's, fought by either player."""
from contextlib import contextmanager

from . import combat as play
from .actors import copy_reading, wait_copy, wait_session_copy
from .native_tools import guest_chat_marker
from .physics import GAMES, dead_flag
from ..checks import Missing, combat, magic
from ..common import FLAMES, IRON_SWORD, LYDIA, MELEE_GAP, POSITION_TOLERANCE, RIGHT_HAND, SPELL_GAP, WEAPON_DRAWN, WOLF
from ..errors import cleanup
from ..evidence import check, until
from ..objects import AnimTrace, GodMode

ONE_HANDED = 6
FIGHTER = "00039CF4"  # a humanoid who can hold the sword


def still(awake):
    """A ragdoll's awake reading (a flag or a count of awake bodies): nothing while it sleeps."""
    if not isinstance(awake, (bool, int)):
        raise Missing(f"ragdoll awake unreadable ({awake!r})")
    return [f"ragdoll awake ({awake})"] if awake else []


@contextmanager
def opponent(ctx, base, name):
    """A restrained NPC on the stage, owned by the host and shown to the guest."""
    npc, session, copy = ctx.spawn_host_npc(base, restrained=True)
    try:
        yield Opponent(ctx, npc, copy, name, session)
    finally:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


@contextmanager
def wolf_facing_guest(ctx):
    """A healthy wolf in front of the guest's drawn sword. Nobody is hurt but the wolf."""
    with opponent(ctx, WOLF, "wolf") as wolf, GodMode(ctx):
        ctx.give_sword("guest")
        ctx.place_before("guest", wolf.copy, MELEE_GAP, wolf.front())
        ctx.draw("guest")
        yield wolf


@contextmanager
def wolf_facing_host(ctx):
    """A wolf one blow from death. The host's next swing is a kill move."""
    with opponent(ctx, WOLF, "wolf") as wolf:
        health = play.npc_health(ctx, wolf.npc)
        ctx.console_on("host", f"{wolf.npc:08X}.damageav health {health - 3:.0f}")
        ctx.give_sword("host")
        ctx.place_before("host", wolf.npc, MELEE_GAP, wolf.front())
        ctx.draw("host")
        until(ctx, "[host] a blow now is a kill move", lambda: play.kill_opportunity(ctx, "host", wolf.npc),
              combat.ready_to_kill, 3, setup=True)
        yield wolf


@contextmanager
def lydia_facing_flames(ctx):
    """Lydia in front of the guest's readied Flames."""
    with opponent(ctx, LYDIA, "Lydia") as lydia:
        ctx.give_spell("guest", FLAMES)
        ctx.place_before("guest", lydia.copy, SPELL_GAP)
        ctx.draw("guest")
        yield lydia


def fighter(ctx):
    return opponent(ctx, FIGHTER, "fighter")


class Opponent:
    def __init__(self, ctx, npc, copy, name, session=None):
        self.ctx, self.npc, self.copy, self.name, self.session = ctx, npc, copy, name, session
        self.shown = (("host", npc), ("guest", copy))

    def front(self):
        return play.heading(self.ctx.actors_on("guest").get(str(self.copy), {}))

    # The guest's sword

    def guest_strikes(self, swing=1):
        """True when the swing killed it or began a kill move."""
        return play.strike_wolf(self.ctx, self.npc, self.copy, play.player_copy(self.ctx, "host"), "melee", swing)

    def guest_fights_to_the_end(self):
        for swing in range(2, 16):  # the first was the hit both games showed
            if self.guest_strikes(swing):
                break
        self.expect_dead()

    def expect_hit_shown(self):
        """The same health on both games, and the enemy's bar on the guest's screen."""
        self.ctx.copy_health_matches(self.npc, self.copy)
        self.ctx.health_bar_shows("client", self.copy)

    def expect_killed_by_guest(self):
        guest = play.player_copy(self.ctx, "host")
        until(self.ctx, "[host] the kill is the guest's",
              lambda: (self.ctx.host_world(self.npc).get("ai") or {}).get("killer"),
              lambda killer: combat.expected(killer, guest, "killer"), 5)

    def expect_same_resting_place(self):
        rest = play.comes_to_rest(self.ctx, "[host] the wolf's body comes to rest",
                                  lambda: (self.ctx.host_world(self.npc).get("placement") or {}).get("position"), 0.5)
        until(self.ctx, "[guest] the copy's body lies with it",
              lambda: copy_reading(self.ctx, "client", self.copy, "actual", owner=rest),
              lambda row: combat.together(row, POSITION_TOLERANCE), 3)

    # The host's kill move

    def host_starts_kill_move(self):
        self.ctx.attack("host")
        until(self.ctx, f"[host] its kill move takes the {self.name}",
              lambda: play.graph_flag(self.ctx, "host", "bIsSynced"),
              lambda paired: combat.expected(paired, True, "bIsSynced"), 3)

    def expect_clear_view_of_kill_move(self, spectator):
        """Every view the spectator has while the pair plays. The victim's body can pass the camera in a kill move."""
        views = 0

        def watched():
            nonlocal views
            view = spectator.view()
            if wrong := spectator.view_problems(view, (self.copy,)):
                check(self.ctx, "the spectator's view of the kill move", view, lambda _: wrong)
            paired = play.graph_flag(self.ctx, "host", "bIsSynced")
            views += paired
            return dict(paired=paired, views=views)

        until(self.ctx, "the spectator watches until the kill move ends", watched, combat.pair_watched, 10)

    # The guest's Flames

    @contextmanager
    def guest_casting_flames(self):
        self.before = play.npc_health(self.ctx, self.npc)
        try:
            self.ctx.cast_spell("guest", self.copy, FLAMES)
            yield
        finally:
            with cleanup(self.ctx):
                self.ctx.stop_casting("guest")

    def expect_guest_seen_casting(self):
        def hand():
            copies = self.ctx.actors_on("host")
            return (copies.get(str(self.ctx.other_player(copies))) or {}).get("casting")

        until(self.ctx, "[host] the guest's copy casts Flames", hand,
              lambda spells: combat.expected(combat.ids(spells, "casting")[RIGHT_HAND], FLAMES, "right hand"), 5)

    def expect_only_host_hurts_her(self):
        """The guest's copy shows the host's damage. It must never take the spell itself as well."""
        def health():
            row = copy_reading(self.ctx, "guest", self.copy, "health", before=self.before,
                                    owner=self.ctx.host_npc_health(self.npc))
            if row["present"] and (twice := combat.spell_damage(row)):
                check(self.ctx, "the copy took the spell itself", row, lambda _: twice)
            return row

        until(self.ctx, f"[host] the Flames hurt {self.name}", health, combat.spell_landed, 3)

    def expect_burning(self):
        self.fire = until(self.ctx, f"[host] {self.name} burns", lambda: self._visuals("host", self.npc),
                          magic.visuals, 3)
        until(self.ctx, "[guest] shows the same fire", lambda: self._visuals("guest", self.copy),
              lambda seen: magic.visuals(seen, self.fire), 3)

    def expect_fire_out(self):
        for (who, actor), seconds in zip(self.shown, (10, 3)):
            until(self.ctx, f"[{who}] the fire goes out", lambda: self._visuals(who, actor),
                  lambda seen: magic.visuals(seen, self.fire, ended=True), seconds)

    def _visuals(self, who, actor):
        return self.ctx.actor_snapshot(who, actor).get("visuals")

    # Death and resurrection

    def is_killed(self):
        self.ctx.console_on("host", f"{self.npc:X}.kill")

    def is_resurrected(self):
        self.ctx.console_on("host", f"{self.npc:X}.resurrect")

    def lies_still(self):
        """Its death has played out, as a player sees the body fall and lie (life state 2, the ragdoll asleep)."""
        def read():
            actor = self.ctx.actor_snapshot("", self.npc)
            return dict(life_state=((actor.get("mod") or {}).get("runtime") or {}).get("life_state"),
                        awake=(actor.get("ragdoll") or {}).get("awake"))
        until(self.ctx, f"[host] the {self.name} has finished dying and lies still", read,
              lambda row: combat.expected(row["life_state"], 2, "life state") + still(row["awake"]), 20)

    def stands_up(self):
        """Back on its feet after the revive, as a player sees it get up."""
        play.knock_state(self.ctx, "", self.npc, f"the {self.name} stands up alive", 15, lying=False, alive=True)

    def expect_dead(self, dead=True):
        until(self.ctx, f"[host] the {self.name} is {'dead' if dead else 'alive'}",
              lambda: dead_flag(self.ctx, "host", self.npc),
              lambda value: combat.expected(value, dead, "dead"), 10)
        description = f"[guest] its copy is {'dead' if dead else 'alive'}"
        problems = lambda value: combat.expected(value, dead, "copy dead")  # noqa: E731
        if not dead and self.session is not None:
            # A revived NPC is a new life: the guest retires the dead body's copy and shows a new one (ComparePopulation);
            # its session finds the current one through the change.
            self.copy = wait_session_copy(self.ctx, description, self.session, "dead", problems, 15)
            self.shown = (("host", self.npc), ("guest", self.copy))
            return
        wait_copy(self.ctx, description, self.copy, "dead", problems, 5 if dead else 15)

    def expect_alive(self):
        self.expect_dead(False)

    def takes_sword(self):
        for command in (f"additem {IRON_SWORD:X} 1", f"equipitem {IRON_SWORD:X} 1"):
            self.ctx.console_on("host", f"{self.npc:X}.{command}")

    def rearms_with_sword_only(self):
        """Its resurrection gave it its outfit back and ended its restraint."""
        for command in ("setrestrained 1", "removeallitems"):
            self.ctx.console_on("host", f"{self.npc:X}.{command}")
        self.takes_sword()

    def expect_copy_holds_sword(self):
        wait_copy(self.ctx, f"[guest] the {self.name}'s copy holds the sword", self.copy, "equipped",
                  lambda worn: [] if IRON_SWORD in combat.ids(worn, "equipment") else [f"sword missing from {worn}"], 15)

    def heading(self):
        """Its facing on the host, degrees from north: a get-up after a revive leaves it facing any way."""
        return round(play.heading((self.ctx.local_player("").get("local_actors") or {}).get(str(self.npc)) or {})) % 360

    @contextmanager
    def attacking_host(self):
        # In its view: a still player behind it is never detected (the view cone in CalculateLOS, 37768).
        self.ctx.place_before("host", self.npc, MELEE_GAP, bearing=self.heading())
        actors = {"": {self.npc: "fighter"}, "client": {self.copy: "fighter"}}
        with AnimTrace(self.ctx, "fighter-attacks", actors, video=False) as self.trace:
            self.ctx.console_on("host", f"{self.npc:X}.setrestrained 0")
            self.ctx.console_on("host", f"{self.npc:X}.startcombat player")
            yield

    def expect_draws_and_swings(self):
        for game in GAMES:
            self.trace.wait_state(game, "fighter", "weapon", WEAPON_DRAWN, 15)
            self.trace.wait(game, "fighter", "weaponSwing", 15)


class OneHanded:
    """Both players' own skill, as they begin the fight."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.before = {who: ctx.skill(who, ONE_HANDED) for who in ("host", "guest")}

    def _now(self, who):
        return dict(before=self.before[who], after=self.ctx.skill(who, ONE_HANDED))

    def expect_only_guest_learns(self):
        until(self.ctx, "[guest] gains One-Handed experience", lambda: self._now("guest"),
              lambda row: combat.experience(row, True), 5)
        guest_chat_marker(self.ctx)
        check(self.ctx, "[host] gains none", self._now("host"), lambda row: combat.experience(row, False))
