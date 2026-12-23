"""A fight with one player is the party's. The host's NPC picks its target and both games show the fight."""
from contextlib import contextmanager
from time import monotonic

from .actors import host_npc
from .combat import npc_health, player_copy, wait_down
from .crime import hud
from .magic import frame, reading, status
from ..checks.population import DELPHINE, ORGNAR
from .world import menu_hours, open_rest, pick_hours
from ..checks import OTHER, crime, fights
from ..checks.combat import expected, frames
from ..common import FIREBOLT, HOME_CELL, INN, INN_DOOR_OUTSIDE, INSTANCE, LYDIA, SPELL_GAP, WOLF
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..objects import GodMode

ANDURS = "00013BA8"
# fCombatStaminaRegenRateMult 0.35 over the resting 10.25 and 5.0, measured on the owner's game.
WOLF_COMBAT_REGEN, PLAYER_COMBAT_REGEN, PLAYER_REGEN = 3.5875, 1.75, 5.0
# Rest.cpp's CombatRefusal and Travel.cpp's TravelRefusal: the party's gates.
WAIT_REFUSAL, TRAVEL_REFUSAL = "You cannot wait while the party is in combat.", " is in combat. The party cannot fast travel."
# 40443's own refusal (off_1420AF308) for an enemy within fHostileActor*Distance (41402).
NATIVE_WAIT_REFUSAL = "You cannot wait when enemies are nearby."
EXECUTION_MARKER, PLATFORM_GUARD = 0x85373, 0x2E1D1
PLATFORM_TRIGGER = 0xDAB6C  # OpeningSceneInterruptTrigger: stage 29 starts the guard's fight with the player


def player_on_host(ctx, who):
    return ctx.client_on_host() if who == "guest" else 0x14


class Foe:
    """One host NPC and its copy on the guest's game."""

    def __init__(self, ctx, npc, copy):
        self.ctx, self.npc = ctx, npc
        self.form = {"host": npc, "guest": copy}

    def stand(self, who, gap, bearing=None):
        self.ctx.place_before(INSTANCE[who], self.form[who], gap, bearing=bearing)

    def struck_by(self, who, swings):
        self.ctx.fight(INSTANCE[who], self.form[who], swings, until_dead=False)

    def hit_by_firebolts(self, who, bolts):
        for bolt in range(1, bolts + 1):
            before = npc_health(self.ctx, self.npc)
            self.ctx.cast_spell(INSTANCE[who], self.form[who], FIREBOLT)
            self.ctx.hit_lands(self.npc, before, f"the {who}'s firebolt {bolt} of {bolts}", 4)

    def approached_by(self, who):
        self.ctx.go_to(INSTANCE[who], self.form[who], 120.0 if who == "guest" else 150.0)

    def leaves_the_fight(self):
        # Freeze first or it takes up the fight again after stopcombat.
        self.ctx.freeze("", self.npc)
        self.ctx.console_on("host", f"{self.npc:X}.stopcombat")

    def expect_targets(self, who, seconds=10):
        wanted = player_on_host(self.ctx, who)
        until(self.ctx, f"the NPC goes for the {who}",
              lambda: (self.ctx.host_world(self.npc).get("ai") or {}).get("combat_target"),
              lambda target: expected(target, wanted, "host target"), seconds)

    def expect_guest_sees_target(self, who):
        until(self.ctx, f"the guest's game shows the NPC after the {who}",
              lambda: guest_target(self.ctx, self.form["guest"], INSTANCE[who]),
              lambda row: expected(row["actual"], row["wanted"], "guest target"), 5)

    def expect_stays_on(self, who):
        holds_target(self.ctx, self.npc, player_on_host(self.ctx, who))

    def expect_enemy_of(self, who):
        player = player_on_host(self.ctx, who)
        until(self.ctx, f"the NPC is the {who}'s enemy",
              lambda: self.ctx.crime_command("", "reaction", actor=self.npc, target=player), crime.enemy, 10)

    def expect_fight_with(self, target):
        """The player it is after is in the fight on both games. The other one's native flag agrees with its copy's and
        is set once the NPC detects that player, as Skyrim sets it; R7 for that player is the party's gates."""
        bystander = OTHER[target]

        def read():
            rows = party(self.ctx)
            seen = self.ctx.crime_command("", "detection", actor=self.npc, target=player_on_host(self.ctx, bystander))
            return dict(rows=rows, detection=(seen or {}).get("level"))

        until(self.ctx, f"the {target} is in the fight and the {bystander}'s own flag agrees on both games", read,
              lambda row: fights.fight_with(row["rows"], target, row["detection"]), 5)

    def expect_combat_regen(self):
        """The wolf's stamina comes back at the combat rate on both games, and each player's and copy's at the rate its
        own native flag gives (Skyrim's 38460, no rule of ours)."""
        def read():
            rows = party(self.ctx)
            for who, game in INSTANCE.items():
                rows[f"the {who} game's wolf"] = fighter(status(self.ctx, game), self.form[who])
            return rows

        wolves = {f"the {who} game's wolf": WOLF_COMBAT_REGEN for who in INSTANCE}
        until(self.ctx, "both games show each body's native regen rate", read,
              lambda rows: fights.native_regen(rows, PLAYER_COMBAT_REGEN, PLAYER_REGEN, wolves), 5)


@contextmanager
def foe(ctx, base, **options):
    with host_npc(ctx, base, **options) as (npc, _, copy):
        yield Foe(ctx, npc, copy)


@contextmanager
def wolf_between_players(ctx):
    """A slow wolf with health to spare. It starts no fight by itself and neither player can die."""
    with GodMode(ctx), foe(ctx, WOLF, restrained=True) as wolf:
        for command in ("setav health 5000", "setav healrate 0", "setav aggression 0", "setav confidence 4",
                        "setav speedmult 30"):
            ctx.console_on("host", f"{wolf.npc:X}.{command}")
        for who, bearing in (("host", 90), ("guest", 270)):
            ctx.give_spell(INSTANCE[who], FIREBOLT)
            ctx.draw(INSTANCE[who])
            wolf.stand(who, SPELL_GAP, bearing)
        ctx.console_on("host", f"{wolf.npc:X}.stopcombat")
        ctx.console_on("host", f"{wolf.npc:X}.setrestrained 0")
        yield wolf


@contextmanager
def wolf_beside_players(ctx):
    with foe(ctx, WOLF) as wolf:
        ctx.place_before("client", player_copy(ctx, "client"), 150)
        yield wolf


@contextmanager
def safe_guest(ctx):
    """The guest takes blows without dying."""
    ctx.god_mode("client", True)
    try:
        yield
    finally:
        with cleanup(ctx):
            ctx.god_mode("client", False)


@contextmanager
def andurs_beside_guest(ctx):
    """Andurs within the guest's reach. The host stands well behind him."""
    with safe_guest(ctx), foe(ctx, ANDURS) as andurs:
        andurs.stand("guest", 110, 0)
        andurs.stand("host", 700, 180)
        yield andurs


@contextmanager
def lydia_beside_guest(ctx):
    """Lydia within reach of the guest's bare hands. The host stands far from both."""
    with safe_guest(ctx), foe(ctx, LYDIA) as lydia:
        lydia.stand("guest", 100)
        lydia.stand("host", 800)
        ctx.equip_weapon("client", 0)
        yield lydia


@contextmanager
def solitude_execution(ctx):
    """Roggvir's execution at the gate, with the guard who watches over the platform."""
    try:
        ctx.scene(at=f"player.moveto {EXECUTION_MARKER:X}")
        with safe_guest(ctx):
            yield Foe(ctx, PLATFORM_GUARD, PLATFORM_GUARD)
    finally:
        with cleanup(ctx):
            ctx.unstage()


def guest_steps_onto_platform(ctx):
    ctx.go_to("client", PLATFORM_TRIGGER, 60.0)


def guest_walks_off_to_beirand(ctx):
    ctx.go_to("client", "beirand", 300.0)  # scene names the people around


@contextmanager
def orgnar_between_players(ctx):
    """Orgnar fights both players in his inn. Neither can die yet."""
    orgnar = Foe(ctx, ORGNAR, ORGNAR)
    try:
        ctx.scene(at=f"coc {INN}")
        ctx.console_on("host", f"{ORGNAR:X}.resurrect")
        for who, side in (("host", 80), ("guest", -80)):
            ctx.god_mode(who, True)
            ctx.console_on(who, f"player.moveto {ORGNAR:X} {side} 0 0")
        for who in INSTANCE:
            ctx.console_on("host", f"{ORGNAR:X}.startcombat {player_on_host(ctx, who):X}")
            ctx.equip_weapon(INSTANCE[who], 0)
        yield orgnar
    finally:
        with cleanup(ctx):
            innkeepers_stop_fighting(ctx)
        for who in INSTANCE:
            with cleanup(ctx):
                ctx.god_mode(who, False)
        with cleanup(ctx):
            expect_host_returns(ctx)
        for npc in (ORGNAR, DELPHINE):
            with cleanup(ctx):
                ctx.freeze("", npc, False)
        with cleanup(ctx):
            ctx.unstage()
        with cleanup(ctx):
            ctx.scene(at=f"coc {HOME_CELL}", pin=False)  # The inn's references differ between the games.


def expect_fights_both(foe):
    ctx = foe.ctx
    players = {who: player_on_host(ctx, who) for who in INSTANCE}
    until(ctx, "both players are the NPC's targets", lambda: reading(ctx, "", "combat_targets", actor=foe.npc),
          lambda row: fights.fought(row, players), 15)


def both_strike_back(foe):
    """The guest's blow makes it a foe the NPC goes on with once the host is dead. The host's keep it on the host."""
    foe.struck_by("guest", swings=1)
    foe.struck_by("host", swings=3)
    foe.expect_targets("host")


def host_dies(ctx):
    ctx.god_mode("host", False)
    ctx.console_on("host", "player.kill")
    wait_down(ctx, "", "the host is down", 15)


def expect_guest_fights_on(foe):
    """The NPC turns to the guest. Their fight keeps the host down for longer than its ten seconds."""
    ctx = foe.ctx
    guest, start = ctx.client_on_host(), monotonic()
    last_seen = None  # a failure tells when the NPC last fought the guest, not only that it no longer does

    def read():
        nonlocal last_seen
        host = status(ctx, "")
        npc = (host.get("world") or {}).get(str(foe.npc)) or {}
        row = dict(target=(npc.get("ai") or {}).get("combat_target"), elapsed=monotonic() - start,
                   host_down=((host.get("game") or {}).get("death") or {}).get("down"))
        if row["target"] == guest:
            last_seen = row["elapsed"]
        row["fought_guest_until"] = last_seen
        if row["host_down"] is False:
            check(ctx, "the host came back during the fight", row, lambda row: expected(row["host_down"], True, "host still down"))
        return row

    until(ctx, "the NPC fights the guest while the host stays down", read,
          lambda row: fights.left_to_fight(row, guest), 15)


def innkeepers_stop_fighting(ctx):
    """Delphine joins Orgnar's fight once she detects him, in Skyrim alone too (39765). Both fights end, hers or not."""
    for npc in (ORGNAR, DELPHINE):  # both frozen first: the one left would draw the other back in
        ctx.freeze("", npc)
    for npc in (ORGNAR, DELPHINE):
        ctx.console_on("host", f"{npc:X}.stopcombat")


def expect_host_returns(ctx):
    wait_down(ctx, "", "the host comes back once nobody fights", 30, False)


def fighter(row, form):
    actor = (row.get("world") or {}).get(str(form)) or {}
    return dict(in_combat=(actor.get("ai_state") or {}).get("in_combat"),
                regen=((actor.get("values") or {}).get("stamina_regen") or {}).get("rate"))


def party(ctx):
    """Each player and its copy of the other one, from one reading a game."""
    rows = {}
    for who, game in INSTANCE.items():
        row = status(ctx, game)
        rows[who] = fighter(row, 0x14)
        rows[f"the {who} game's copy"] = fighter(row, ctx.other_player(row.get("actors") or {}))
    return rows


def expect_party_in_combat(ctx):
    until(ctx, "both players are in the fight on both games", lambda: party(ctx),
          lambda rows: fights.in_combat(rows, True), 5)


def bystander_cannot_wait(ctx, who):
    """That player presses Wait (T) a spell gap from the wolf. Skyrim's gate (40443, 41402: an actor within
    fHostileActorInteriorDistance that targets the player or should attack it) refuses it with no menu on the host's
    game, where the wolf is the party's enemy (our answer to 37534), and on the guest's game if the copy's fight lists
    the guest, its own flag. Otherwise the menu opens, it confirms an hour and the party's gate (Rest.cpp) refuses it."""
    game = INSTANCE[who]

    shown = hud(ctx, game).get("shown")
    open_rest(ctx, game, False)

    def answer():
        return dict(native=NATIVE_WAIT_REFUSAL in crime.new_lines(hud(ctx, game), shown),
                    menu=menu_hours(ctx, game) is not None)

    row = until(ctx, f"[{who}] Wait answers", answer,
                lambda r: [] if r["native"] or r["menu"] else ["neither the Wait menu nor Skyrim's refusal"], 5)
    row["in_combat"] = party(ctx)[who].get("in_combat")
    check(ctx, f"[{who}] Skyrim's gate answers as the wolf's side and the {who}'s flag say", row,
          lambda r: fights.wait_answer(r["native"], who == "host", r["in_combat"]))
    if row["native"]:
        return
    before = fights.lines_with(ctx.system_chat(game), WAIT_REFUSAL)
    pick_hours(ctx, game, 1)

    def read():
        return dict(lines=ctx.system_chat(game), menu=ctx.shared_wait_menu(game))

    until(ctx, f"[{who}] the party refuses the wait and closes the menu", read,
          lambda r: fights.refused(r["lines"], before, WAIT_REFUSAL) + (
              ["the Wait menu is still open"] if r["menu"] else []), 5)


def bystander_cannot_fast_travel(ctx, who):
    """That player fast travels (the console's FastTravel queues the move the map confirms): both games show the party's
    refusal and the player stays in its cell."""
    game = INSTANCE[who]
    before = {other: fights.lines_with(ctx.system_chat(INSTANCE[other]), TRAVEL_REFUSAL) for other in INSTANCE}
    cell = ctx.player_cell(game)
    ctx.console_on(game, f"fasttravel {INN_DOOR_OUTSIDE:X}")

    def read():
        return {other: ctx.system_chat(INSTANCE[other]) for other in INSTANCE} | dict(cell=ctx.player_cell(game))

    until(ctx, f"both games refuse the {who}'s fast travel", read,
          lambda row: fights.travel_refused(row, before, cell, TRAVEL_REFUSAL), 5)


def expect_party_at_peace(ctx):
    until(ctx, "both players are out of the fight on both games", lambda: party(ctx),
          lambda rows: fights.in_combat(rows, False), 10)


def expect_compass_enemy(ctx):
    until(ctx, "both compasses mark one enemy",
          lambda: {who: ctx.compass_enemies(game) for who, game in INSTANCE.items()},
          lambda rows: fights.compass(rows, 1), 10)


def expect_guest_eye_open(ctx):
    """The guest's own stealth eye and the one the host works out for it."""
    def read():
        return {who: crime.eye(ctx.crime_command(INSTANCE[who], "stealth_meter", actor=form))
                for who, form in (("host", ctx.client_on_host()), ("guest", 0x14))}

    until(ctx, "the guest's eye is wide open on both games", read, lambda rows: fights.eyes(rows, 100, 5), 5)


def guest_target(ctx, copy, second):
    world = status(ctx, "client").get("world") or {}
    npc = world.get(str(copy)) or {}
    wanted = 0x14 if second else next((int(k) for k, v in world.items() if k != "20" and v.get("player")), None)
    if not wanted:
        raise Inconclusive("host copy unavailable on guest")
    return dict(actual=(npc.get("ai_state") or {}).get("combat_target"), wanted=wanted)


def holds_target(ctx, npc, wanted):
    start = frame(ctx, "")

    def read():
        host = status(ctx, "")
        foe = (host.get("world") or {}).get(str(npc)) or {}
        row = dict(target=(foe.get("ai") or {}).get("combat_target"), frame=(host.get("frames") or {}).get("frames"))
        if row["target"] is not None and row["target"] != wanted:
            check(ctx, "the enemy flipped away from the higher-damage player", row,
                  lambda state: expected(state["target"], wanted, "host target"))
        return row

    until(ctx, "the new target survives native reevaluation for 300 frames",
          read, lambda row: expected(row["target"], wanted, "host target") + frames(row["frame"], start, 300), 15)
