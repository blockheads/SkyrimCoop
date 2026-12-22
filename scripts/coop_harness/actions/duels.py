"""Blows, kills and kill moves between the two players."""
from contextlib import contextmanager
from time import monotonic

from . import combat as play
from .fallen import OTHER
from .magic import reading, status
from ..checks import combat, death
from ..common import FIREBOLT, FIRE_DAMAGE, INSTANCE, IRON_ARROW, MELEE_GAP, SPELL_GAP
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..objects import AnimTrace, RagdollTrace

BACKSTAB = "pa_KillMove1HMBackStab"
BACKSTAB_GAP = 140  # the walking victim is in reach by the time the swing starts
FACING_LIMIT = 5  # degrees: a copy's heading is its owner's, to its last sample


@contextmanager
def duel(ctx, *, attacker, victim):
    """Both players in full health. Their arrows, hands and health are restored at the end."""
    heal(ctx)
    arrows = {who: play.count_item(ctx, who, IRON_ARROW) for who in OTHER}
    try:
        yield Duel(ctx, attacker, victim)
    finally:
        with cleanup(ctx):
            ctx.sheathe(attacker)
        for who, count in arrows.items():
            with cleanup(ctx):
                ctx.take_back(who, IRON_ARROW, count)
        with cleanup(ctx):
            heal(ctx)


def heal(ctx):
    for who in OTHER:
        ctx.console_on(who, "player.restoreav health 10000")


class Duel:
    def __init__(self, ctx, attacker, victim):
        self.ctx, self.attacker, self.victim = ctx, attacker, victim
        self.copy = play.player_copy(ctx, attacker)

    # One hit

    def hits_with_sword(self):
        self._readies("sword", MELEE_GAP, self.ctx.give_sword)
        self.ctx.attack(self.attacker)

    def hits_with_arrow(self):
        self._readies("arrow", SPELL_GAP, self.ctx.give_bow)
        self.ctx.shoot(self.attacker, self.copy)

    def hits_with_firebolt(self):
        self._readies("firebolt", SPELL_GAP, self.ctx.give_spell, FIREBOLT)
        self.effect = reading(self.ctx, self.victim, "spell_effect", spell=FIREBOLT, effect=FIRE_DAMAGE)
        self.since = self.ctx.engine_events(self.victim)[1]
        self.ctx.cast_spell(self.attacker, self.copy, FIREBOLT)

    def _readies(self, weapon, gap, give, *item):
        self.ctx.sheathe(self.attacker)
        heal(self.ctx)  # a wounded victim regenerates, which would hide part of the damage
        give(self.attacker, *item)
        self.ctx.place_before(self.attacker, self.copy, gap)
        self.ctx.draw(self.attacker)
        self.weapon, self.before = weapon, play.player_health(self.ctx, self.victim)
        self.asked = play.asked_damage(self.ctx, self.attacker)

    def expect_one_hit(self):
        """The damage the attacker's game asked for, once, on both games. The victim takes up no fight."""
        row = self._after_hit()
        asked = (play.asked_damage(self.ctx, self.attacker) - self.asked) / 100
        check(self.ctx, f"one {self.weapon} hit", dict(row, asked=asked), combat.single_hit)

    def expect_one_firebolt(self):
        """One application of the spell, its damage within the burn it can do. The victim takes up no fight."""
        row = self._after_hit()
        events, _ = self.ctx.engine_events(self.victim, self.since, strict=True)
        casters = [e.get("caster") for e in events if e["kind"] == "magic_effect_apply"
                   and e.get("effect") == FIRE_DAMAGE and e.get("target") == 0x14]
        check(self.ctx, "one Firebolt", dict(row, effect=self.effect, applications=len(casters), sources=casters,
                                             caster=play.player_copy(self.ctx, self.victim)), combat.firebolt_hit)

    def _after_hit(self):
        return play.observe_hit(self.ctx, self.attacker, self.victim, self.copy, self.weapon, self.before)

    # A killing blow

    def steps_up_with_sword(self):
        self.ctx.give_sword(self.attacker)
        self.ctx.place_before(self.attacker, self.copy, MELEE_GAP)
        self.ctx.draw(self.attacker)

    def steps_behind_with_sword(self):
        self.ctx.give_sword(self.attacker)
        self.ctx.draw(self.attacker)
        facing = play.heading(self.ctx.player_snapshot(self.victim).get("placement") or {})
        placed = self.ctx.place_before(self.attacker, self.copy, BACKSTAB_GAP, (facing + 180) % 360)
        # A blocked back puts the attacker up to 160 degrees round: the victim turns its back to where it stands.
        self._victim_faces((play.measured(placed.get("bearing"), "placed bearing") + 180) % 360)

    def _victim_faces(self, goal):
        self.ctx.console_on(self.victim, f"player.setangle z {goal:.3f}")

        def read():
            return dict(own=play.heading(self.ctx.player_snapshot(self.victim).get("placement") or {}),
                        copy=play.heading(self.ctx.actors_on(self.attacker).get(str(self.copy)) or {}))

        until(self.ctx, f"[{self.victim}] faces {goal:.0f} on both games", read,
              lambda row: combat.faces(row, goal, FACING_LIMIT), 3)

    def wounds_victim(self):
        """One blow from death on both games."""
        play.wound_player(self.ctx, self.victim)
        play.copy_near_death(self.ctx, self.attacker, self.copy, 5, 5)

    def swings(self):
        self.ctx.attack(self.attacker)

    def expect_no_kill_move(self):
        """Read as the victim dies. A kill move would still be playing."""
        check(self.ctx, f"[{self.attacker}] killed with a plain swing",
              play.graph_flag(self.ctx, self.attacker, "bIsSynced"),
              lambda paired: combat.expected(paired, False, "bIsSynced"))

    def expect_killer_named(self):
        """Both chats and the victim's own game name the attacker."""
        names = {who: self.ctx.player_record(who).get("name") for who in OTHER}
        if any(not isinstance(name, str) or not name for name in names.values()):
            raise Inconclusive(f"missing player names {names}")
        line = f"{names[self.victim]} was killed by {names[self.attacker]}."
        for who in OTHER:
            until(self.ctx, f"[{who}] the chat names the killer", lambda: self.ctx.system_chat(who),
                  lambda lines: [] if line in combat.require(lines, "system chat", list) else [f"missing {line!r}"], 5)

        def killer():
            row = status(self.ctx, self.victim)
            return dict(killer=(((row.get("world") or {}).get("20") or {}).get("ai") or {}).get("killer"),
                        copy=self.ctx.other_player(row.get("actors") or {}))

        until(self.ctx, f"[{self.victim}] Skyrim names the {self.attacker}'s copy", killer, combat.killed_by_copy, 5)

    @contextmanager
    def backstab_on_the_move(self):
        """Both players move as the swing starts. Both games are traced until the block ends."""
        mine, theirs = INSTANCE[self.attacker], INSTANCE[self.victim]
        attacker_copy = play.player_copy(self.ctx, self.victim)
        actors = {mine: {0x14: "attacker", self.copy: "victim"}, theirs: {0x14: "victim", attacker_copy: "attacker"}}
        bodies = {self.victim: {0x14: "the victim"}, self.attacker: {self.copy: "its copy"}}
        with AnimTrace(self.ctx, "player-backstab", actors, video=False) as trace, \
             RagdollTrace(self.ctx, "player-backstab", bodies) as fall:
            yield Backstab(self, trace, fall, moving_swing(self.ctx, trace, self))


@contextmanager
def plain_swings(ctx):
    """No kill moves: a blow at a player near death is otherwise always one."""
    ctx.say("host", "/killmove 0")
    try:
        yield
    finally:
        with cleanup(ctx):
            ctx.say("host", "/killmove default")


def moving_swing(ctx, trace, duel):
    held = []
    try:
        ctx.press(duel.attacker, "forward")
        held.append((duel.attacker, "forward"))
        ctx.press(duel.victim, "strafe_left")
        held.append((duel.victim, "strafe_left"))
        ctx.face(duel.attacker, duel.copy)
        ctx.press(duel.attacker, "right")
        held.insert(0, (duel.attacker, "right"))  # the attack comes up before either movement
        return trace.wait(INSTANCE[duel.attacker], "attacker", BACKSTAB, 2, kind="action")
    finally:
        for who, button in held:
            with cleanup(ctx):
                ctx.release(who, button)


class Backstab:
    def __init__(self, duel, trace, fall, start):
        self.duel, self.trace, self.fall, self.start = duel, trace, fall, start

    def expect_death_after_the_blow(self):
        """Neither body of the victim may die before the attacker's clip lands its blow."""
        mine, theirs = INSTANCE[self.duel.attacker], INSTANCE[self.duel.victim]
        start = self.start["time"]
        self.trace.wait_state(mine, "attacker", "bIsSynced", True, 3, after=start)
        blow = self.trace.wait(mine, "attacker", "HitFrame", 5, after=start)["time"]
        died = self.trace.wait(theirs, "victim", "KillActor", 6, after=start)["time"]
        early = [e["time"] for e in self.trace.entries if (e["game"], e["who"], e["kind"]) == (mine, "victim", "graph")
                 and e["event"] == "KillActor" and e["time"] < blow]
        check(self.duel.ctx, "the backstab runs through the blow",
              dict(start=start, blow=blow, death=died, early=early), combat.backstab)

    def expect_same_fall(self):
        """The copy's body moves as the victim's own does, until two seconds after both lie still."""
        ctx, duel = self.duel.ctx, self.duel
        bodies = ((duel.victim, 0x14), (duel.attacker, duel.copy))

        def awake():
            self.trace.take()
            self.fall.take()
            return {who: [part.get("awake") for part in ctx.ragdoll_of(who, actor)] for who, actor in bodies}

        # A body that never rests is judged against its owner below, not here.
        play.observe_window(ctx, "both bodies of the victim come to rest", awake, death.asleep, 5)
        rested = monotonic()
        until(ctx, "two seconds at rest", lambda: monotonic() - rested, lambda t: combat.elapsed(t, 2), 3)
        self.fall.take()
        check(ctx, "the copy falls as the victim",
              dict(frames={who: len(self.fall.frames(who, actor)) for who, actor in bodies},
                   beyond=self.fall.beyond_owner(*bodies[0], *bodies[1])), combat.same_fall)


# Crossed kill moves

@contextmanager
def armed_players(ctx):
    for who in OTHER:
        ctx.give_sword(who)
    try:
        yield CrossedSwings(ctx)
    finally:
        with cleanup(ctx):
            heal(ctx)


class CrossedSwings:
    def __init__(self, ctx):
        self.ctx = ctx
        self.copies = {game: play.player_copy(ctx, game) for game in play.GAMES}

    def both_swing_at_once(self):
        """Both swing at once. Each game starting its own pair before it hears of the other (crossed, R1) and one
        game's pair reaching the other first, whose swing then stays plain (R2), are both Skyrim's rules played out."""
        self.ctx.kill_move_exchange(self.copies)

    def expect_one_winner(self):
        down = check(self.ctx, "one player survives the exchange", play.down_states(self.ctx), death.one_winner)
        self.winner, self.loser = sorted(play.GAMES, key=down.get)

    def winner_walks_away(self):
        start = play.position(self.ctx.player_snapshot(self.winner))
        self.ctx.hold_key(self.winner, "s", 2.0)
        until(self.ctx, "the winner walks away from the pair",
              lambda: play.position(self.ctx.player_snapshot(self.winner)),
              lambda now: combat.moved(now, start, 120), 3)

    def expect_copy_and_skeleton_walk_along(self):
        until(self.ctx, "the loser's game shows the winner where it walked",
              lambda: play.winner_positions(self.ctx, self.winner, self.loser, self.copies),
              lambda row: combat.together(row, 30, strict=True), 3)
        ids = {"host": self.copies[""], "guest": self.copies["client"]}
        ids["guest" if self.winner else "host"] = 0x14
        self.ctx.name_handle("winner", ids)
        self.ctx.expect("winner", "skeleton", game=self.loser or "host", within=5.0, seconds=1.0)

    def expect_loser_back(self):
        until(self.ctx, "the loser comes back", lambda: play.down_states(self.ctx), death.both_up, 30)
