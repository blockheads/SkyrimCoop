"""Traps (docs/re/systems/traps.md): who a trap touched and hurt, in each game."""
import math
import time
from contextlib import contextmanager
from dataclasses import dataclass
from types import SimpleNamespace

from ..checks import Missing, traps
from ..checks.inventory import number, point
from ..common import BASELINE_SAVE, INSTANCE
from ..comparisons import first_body
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample, until
from .physics import event_cursors, events_since

TRAP_RESET_S = 3.0  # The blades, the wall and their plates return to rest with nobody on them.
ARMED_RELOADS = 2  # A spent rocks trap reloads the party's baseline save at most twice before giving up.
# Skyrim.esm placements in WarehouseTraps (000243DF): each cluster's hanging rocks before its tripwire snaps.
ROCK_HANGING = dict(
    host={
        0x7997E: (5054, -3021, 143), 0x7997F: (5050, -3100, 143), 0x79980: (5064, -3040, 203),
        0x79981: (5125, -3054, 158), 0x79982: (5108, -3105, 208), 0x79983: (5043, -3082, 255),
        0x79984: (5070, -3062, 292), 0x79985: (5074, -3019, 272),
    },
    guest={
        0x7996F: (4991, -2668, 134), 0x79970: (5114, -2537, 143), 0x79971: (5185, -2510, 122),
        0x79972: (5199, -2607, 133), 0x79973: (5164, -2455, 129), 0x79974: (5087, -2459, 132),
        0x79975: (5044, -2635, 141), 0x79977: (4993, -2615, 133), 0x79978: (5112, -2626, 136),
        0x79979: (5031, -2578, 136), 0x7997A: (5231, -2487, 129),
    },
)
BARROW_DRAUGR = 0x39FE1  # It wakes and fights whoever stands by the pillars.
PILLAR_ROOM = (5000, -500, -754)
# Where coc arrives. Far from the pillars too: a puzzle pillar plays its start pose on a game once that game's player
# comes near (AA8CC, 20261220-0445), so a player waiting beside it leaves it turned on that game alone.
BARROW_ENTRY = (-7211, 1082, 573)


@dataclass(frozen=True)
class Site:
    """Where a trap catches each player, where that player waits between rounds, and what sets the trap off."""
    name: str
    away: dict
    at: dict | None = None
    trigger: str | tuple | None = None  # A lever, or where the other player stands. None: the victim's own step.
    walk_onto: str | None = None  # Walked into from `away`, as these miss a player who is placed there.
    within: float = 60.0
    seconds: float = 6.0
    health: int = 100
    far: tuple | None = None  # Out of sight, where a game's camera no longer keeps the trap's animation running.
    parts: tuple = ()  # Bases of what falls: where each lies goes in the round's sample, so a miss says if it fell.
    armed: dict | None = None  # Per-victim {ref: (x, y, z)} expected before a round; spent reloads the cell first.


BLADES = Site("swinging blades", at=dict(host=(6336, -7168, -2300), guest=(6336, -7168, -2300)),
              away=dict(host=(7400, -7168, -2300), guest=(7480, -7168, -2300)),
              trigger=(8212, -6622, -2112), health=1000)
DARTS = Site("pillar darts", at=dict(host=(5000, -1050, -767), guest=(5000, -1050, -767)),
             away=dict(host=PILLAR_ROOM, guest=PILLAR_ROOM), trigger="AA8C3", seconds=4)
SPIKE_WALL = Site("spike wall", at=dict(host=(8589, -5338, -2045), guest=(8589, -5338, -2045)),
                  away=dict(host=(8650, -5000, -2035), guest=(8700, -5100, -2035)), health=1000, far=BARROW_ENTRY)
FLAME_JETS = Site("flame jets", at=dict(host=(-1345, -40, 230), guest=(-1345, -40, 230)),
                  away=dict(host=(-1345, -500, 230), guest=(-1265, -500, 230)),
                  trigger=(-1447, -82, 230), seconds=7)
FIRE_PLATE = Site("fire plate", at=dict(host=(3328, -480, -128), guest=(3328, -480, -128)),
                  away=dict(host=(3100, -380, -128), guest=(3100, -480, -128)), seconds=5)
ROCKS = Site("falling rocks", at=dict(host=(5115, -3048, -121), guest=(5120, -2491, -121)),
             away=dict(host=(5110, -2800, -121), guest=(5110, -2280, -121)),
             parts=(0x79922, 0x79923), armed=ROCK_HANGING)
MACE = Site("swinging mace", away=dict(guest=(1536, -1250, -128)), walk_onto="2464D")
LOGS = Site("log pile", at=dict(guest=(5500, -650, -128)), away=dict(guest=(5300, -700, -128)), trigger="78EE0")
GAS_PLATE = Site("gas plate", away=dict(host=(-1121, -2420, 266), guest=(-1121, -2420, 266)),
                 walk_onto="FDA6B", within=35.0, seconds=5, health=300)


def trap_round(ctx, game, at, gap, holder_at, use, pull, walk_on, walk_within, seconds):
    other = "client" if not game else ""
    actions = []
    # Stage a stationary victim before a separate trigger. A pressure plate, on the other
    # hand, can hurt the player during put_player's half-second settling time.
    separate_trigger = holder_at or use or pull
    if separate_trigger and not walk_on:
        ctx.put_player(game, at, gap)
    since = event_cursors(ctx)
    before = check(ctx, "health before trap fires", ctx.player_health(game), traps.initial_health, setup=True)
    if walk_on:
        ctx.reach(game, walk_on, walk_within, False)
        actions.append(ctx.player_health(game))
    elif not separate_trigger:
        ctx.put_player(game, at, gap)
    if holder_at:
        ctx.put_player(other, holder_at)
    if use:
        ctx.name_handle("trap_lever", {"host": int(use, 16), "guest": int(use, 16)})
        ctx.use(game, "trap_lever")
    if pull:
        ctx.put_player(other, pull, 120.0)
        ctx.name_handle("trap_lever", {"host": int(pull, 16), "guest": int(pull, 16)})
        ctx.use(other, "trap_lever")

    end = time.monotonic() + seconds
    if use or pull:
        actions.append(ctx.player_health(game))
    watch = []
    while time.monotonic() < end:
        now = ctx.player_health(game)
        if not watch or now != watch[-1]:
            watch.append(now)
        time.sleep(0.03)
    row = dict(before=before, actions=actions, watch=watch, struck={},
               ended=(ctx.actor_place(game, 0x14) or {}).get("position"))
    final = ctx.player_health(game)
    try:
        row["hits"] = traps.damage(row)
        row["samples"] = [before, *actions, min(before, *actions, *watch, number(final, "final health"))]
        for label, side in INSTANCE.items():
            events = events_since(ctx, side, since[side])
            row[label] = traps.contacts(events, 12)
            targets = (0x14, ctx.other_player_form(side))
            row["struck"][label] = [f"{target:X} by {cause:X}" for target, cause in traps.hits(events, targets)][:8]
    except (Missing, Inconclusive) as error:
        sample(ctx, "trap round", row, gap=str(error))
        raise Inconclusive(f"trap round: {error}") from error
    return row


class Trap:
    """One trap, and every measured round of each player in it."""

    def __init__(self, ctx, site, *, reload=None):
        self.ctx, self.site, self.reload = ctx, site, reload
        self.rounds = dict(host=[], guest=[])

    def _ensure_armed(self, victim, game):
        """A single-use trap already tripped by something else reloads the party's save and enters fresh first."""
        hanging = self.site.armed and self.site.armed.get(victim)
        if not hanging:
            return None
        for attempt in range(ARMED_RELOADS + 1):
            lying = self.lying(game)
            try:
                problems = traps.armed(lying, hanging)
            except Missing as error:
                raise Inconclusive(f"[{victim}] {self.site.name} armed check: {error}") from error
            if not problems:
                return attempt
            sample(self.ctx, f"[{victim}] {self.site.name} spent before round (attempt {attempt + 1})",
                   dict(lying=lying, problems=problems))
            if attempt == ARMED_RELOADS or not self.reload:
                suffix = f"after {attempt} reload{'s' if attempt != 1 else ''}"
                raise Inconclusive(f"[{victim}] {self.site.name} already spent before the round ({suffix}): "
                                   + "; ".join(problems))
            self.reload()

    def set_off(self, *, victim, by):
        """`by` springs the trap once on `victim`, whose health its own game watches for the whole swing or burn."""
        ctx, site, game = self.ctx, self.site, INSTANCE[victim]
        lever = site.trigger if isinstance(site.trigger, str) else None
        plate = site.trigger if lever is None else None
        reloads = self._ensure_armed(victim, game)
        with toughened(ctx, game, site.health):
            ctx.put_player(game, site.away[victim])
            if plate:
                ctx.put_player(INSTANCE[by], site.away[by])
            time.sleep(TRAP_RESET_S)
            ctx.console_on(game, f"player.restoreav health {site.health}")
            time.sleep(0.5)
            parts = {"before": self.lying(game)} if site.parts else {}
            row = trap_round(ctx, game, site.at and site.at[victim], 0.0, plate, lever if by == victim else None,
                             lever if by != victim else None, site.walk_onto, site.within, site.seconds)
            if site.parts:
                row["parts"] = {**parts, "after": self.lying(game)}
            if reloads is not None:
                row["armed"] = True
                if reloads:
                    row["reloads"] = reloads
            self.rounds[victim].append(row)
            sample(ctx, f"[{victim}] {site.name} round {len(self.rounds[victim])}, set off by the {by}", row)
            ctx.put_player(game, site.away[victim])

    def lying(self, game):
        """Where each of the trap's parts is on that game: {reference: [x, y, z]}."""
        return {f"{ref:X}": [round(c) for c in row.get("position_3d") or row["position"]]
                for ref, row in self.ctx.world_state(game).items() if row.get("base") in self.site.parts}

    def send_far(self, who):
        self.ctx.put_player(INSTANCE[who], self.site.far)

    def expect_hurt(self, victim):
        self._expect(victim, self.rounds[victim][-1:], 1)

    def expect_hurt_at_least_once(self, victim, *, rounds):
        """For ports that fire at random. One hit in all the rounds is enough."""
        self._expect(victim, self.rounds[victim], rounds)

    def _expect(self, victim, results, rounds):
        check(self.ctx, f"[{victim}] hurt by the {self.site.name} on its own game",
              dict(results=results, rounds=rounds, least=1), traps.hurt)


@contextmanager
def toughened(ctx, game, health):
    """Enough health to outlive the trap and no regeneration to hide a hit."""
    ctx.console_on(game, f"player.setav health {health}")
    try:
        ctx.console_on(game, "player.modav healrate -0.7")
        try:
            yield
        finally:
            with cleanup(ctx):
                ctx.console_on(game, "player.modav healrate 0.7")
    finally:
        with cleanup(ctx):
            ctx.console_on(game, f"player.restoreav health {health}")
        with cleanup(ctx):
            ctx.console_on(game, "player.setav health 100")


@contextmanager
def trap_cell(ctx, cell, **sites):
    def reload_cell():
        ctx.unstage()
        ctx.retry(BASELINE_SAVE)
        ctx.scene(at=f"coc {cell}")

    try:
        ctx.scene(at=f"coc {cell}")
        yield SimpleNamespace(**{name: Trap(ctx, site, reload=reload_cell) for name, site in sites.items()})
    finally:
        with cleanup(ctx):
            ctx.unstage()


@contextmanager
def bleak_falls_barrow(ctx):
    with trap_cell(ctx, "BleakFallsBarrow01", blades=BLADES, darts=DARTS, spike_wall=SPIKE_WALL) as barrow:
        ctx.console_on("host", f"{BARROW_DRAUGR:X}.kill")
        yield barrow


@contextmanager
def morvunskar(ctx):
    """The fort's flame jets, with its mages' combat AI off meanwhile."""
    with trap_cell(ctx, "Morvunskar01", flame_jets=FLAME_JETS) as fort:
        ctx.console_on("host", "tcai")
        try:
            yield fort
        finally:
            with cleanup(ctx):
                ctx.console_on("host", "tcai")


def trap_warehouse(ctx):
    """The game's own trap test cell. Its rocks, mace and logs fire once per load."""
    return trap_cell(ctx, "WarehouseTraps", fire_plate=FIRE_PLATE, rocks=ROCKS, mace=MACE, logs=LOGS,
                     gas_plate=GAS_PLATE)


def body_views(ctx, game, ids):
    refs = ctx.world_state(game, [int(i, 16) for i in ids])
    result = {}
    for ref in ids:
        body = first_body(refs.get(int(ref, 16)))
        result[ref] = None if body is None else dict(motion=body.get("motion"), position=body.get("position"))
    return result


def horse_health(ctx, game, actor):
    return (ctx.actor_state(game, actor).get("values") or {}).get("health")


class TrapActions:
    def floor_under(ctx, instance, at, above=120.0, below=300.0, met=None):
        """The floor under `at` [x, y, z] in that game, as the character controller meets it (a ray down, layer 30):
        its point, or a failure naming what the ray found (nothing, a wall, a ceiling). `met` (a dict) gets the ray
        that gave it: its reference and layer."""
        x, y, z = at
        start = z + above
        for _ in range(6):  # a surface well above `at` (a beam's top) is passed under: the floor nearest `at`
            for _ in range(10):  # a frame's picks can be spent: the next frame's
                reply = ctx.game(instance).rpc({"cmd": "ray", "from": [x, y, start], "to": [x, y, z - below], "layer": 30}) or {}
                if reply.get("ok"):
                    break
                time.sleep(0.05)
            ray = reply.get("ray") or {}
            if not reply.get("ok") or not ray.get("hit"):
                raise Inconclusive(f"[{instance or 'host'}] no floor within {below:.0f} below {at}: {reply}")
            try:
                floor = point(ray.get("point"), "floor")
                steep = point(ray.get("normal"), "surface normal")[2] < 0.7
            except Missing as error:
                raise Inconclusive(f"floor under {at}: {error}") from error
            if ray.get("layer") == 12 or steep:  # trigger or tripwire
                start = floor[2] - 0.5
            elif ray.get("simulated") and floor[2] > z + 2:  # a loose item over the feet (a kettle kicked up): not ground
                start = floor[2] - 0.5
            elif floor[2] >= z + 60:
                start = floor[2] - 8
            else:
                if met is not None:
                    met.clear()
                    met.update(ray)
                return floor
        raise Inconclusive(f"[{instance or 'host'}] no usable floor under {at}: {ray}")

    def put_player(ctx, instance, at, gap=0.0):
        """That game's player at `at`: [x, y, z] on the floor a ray finds under it (fails if none, never a blind setpos),
        or a reference (hex string) it then stands `gap` units from on a floor the plugin checked with rays, facing it.
        Returns once it stands there, not falling."""
        try:
            if isinstance(at, str):
                ctx.player_command(instance, {"cmd": "place", "target": int(at, 16), "distance": gap or 1.0})
                return
            floor = ctx.floor_under(instance, at)
            ctx.player_command(instance, {"cmd": "place", "position": [floor[0], floor[1], floor[2] + 2.0]})
        except GameCrash:
            raise
        except TestFailure as error:
            raise Inconclusive(f"could not stand at {at}: {error}") from error
        time.sleep(0.5)
        where = (ctx.actor_place(instance, 0x14) or {}).get("position")
        check(ctx, f"[{instance or 'host'}] on floor at {at}", dict(where=where, floor=floor), traps.standing, setup=True)

    def body_readings(ctx, ids, motion=None):
        """Host motion and place before a reload."""
        return check(ctx, "host bodies before load", body_views(ctx, "", ids), lambda row: traps.motion_readings(row, motion))

    def expect_bodies_as_host(ctx, ids, seconds=5.0, within=20.0, like=None):
        """Every observation must match, even if a falling rock later snaps back."""
        start = time.monotonic()
        while True:
            row = dict(host=body_views(ctx, "", ids), guest=body_views(ctx, "client", ids),
                       seconds=time.monotonic() - start)
            check(ctx, f"bodies as host at {row['seconds']:.1f}s", row, lambda pair: traps.as_host(pair, within, like))
            if time.monotonic() - start >= seconds:
                return {ref: body["motion"] for ref, body in row["host"].items()}
            time.sleep(0.5)

    def rider_meets_trap(ctx, instance, horse, base="7144D", ahead=400.0, aside=500.0, seconds=4.0):
        """The guest's player, riding `horse`, rides onto a trap (`base`: a bear trap, which fires on OnTriggerEnter) the
        host placed `ahead` units before it (the host's player then `aside` units to the right): the guest's game takes
        exactly one hit with no actor cause on the horse (TESHitEvent) and its health drops, and the host's copy shows it; else fails naming
        each game's trap contacts and hits. Returns the health before and after."""
        if instance not in ("client", "guest"):
            raise ctx.failure(f"rider_meets_trap: the rider is the guest's player (the host's stages the trap), not {instance!r}")
        placement = ctx.player_snapshot("client").get("placement") or {}
        try:
            at = point(placement.get("position"), "rider position")
            heading = point(placement.get("rotation"), "rider rotation")[2]
        except Missing as error:
            raise Inconclusive(str(error)) from error
        # Skyrim's heading: 0 north (+y), clockwise.
        spot = [at[0] + ahead * math.sin(heading), at[1] + ahead * math.cos(heading), at[2]]
        ctx.put_player("", spot)
        trap = ctx.place_object(base)
        ctx.put_player("", [spot[0] + aside * math.cos(heading), spot[1] - aside * math.sin(heading), spot[2]])
        owner, copy = ctx.resolve(horse, "client"), ctx.resolve(horse, "")

        before = check(ctx, "horse health before ride", horse_health(ctx, "client", owner), traps.initial_health, setup=True)
        since = event_cursors(ctx)
        ctx.hold_key("client", "w", seconds)

        def read_hit():
            guest = events_since(ctx, "client", since["client"])
            row = dict(before=before, health=horse_health(ctx, "client", owner), trap=trap,
                       causes=traps.causes(guest, owner))
            if row["causes"] and row["causes"] != [0]:
                check(ctx, "horse hit count and cause", row, traps.horse_hit)
            host = events_since(ctx, "", since[""])
            row["contacts"] = {"host": traps.contacts(host, 6, names=True),
                               "guest": traps.contacts(guest, 6, names=True)}
            return row

        hurt = until(ctx, "[guest] the trap hurts the horse", read_hit, traps.horse_hurt, 5)
        after = hurt["health"]
        until(ctx, "[host] its copy of the horse shows the hit",
              lambda: dict(copy=horse_health(ctx, "", copy), owner=after), traps.horse_copy, 5)
        # A second hit can land while the copy catches up.
        try:
            final = read_hit()
        except Missing as error:
            raise Inconclusive(str(error)) from error
        check(ctx, "horse took one hit through copy agreement", final, traps.horse_hit)
        return {"before": before, "after": after}

    def other_player_form(ctx, instance):
        """That game's copy of the other player (0: none)."""
        try:
            return ctx.other_player(ctx.actors_on(instance)) or 0
        except GameCrash:
            raise
        except TestFailure:
            return 0
