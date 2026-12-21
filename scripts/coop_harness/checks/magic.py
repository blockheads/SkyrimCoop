"""Evidence from the effect list, spell events, transformation scripts and the drawn model."""
import math

from . import Missing, findings
from .combat import expected, frames, ids, number, point, require


def visuals(values, wanted=(), *, ended=False):
    seen = set(ids(values, "visuals"))
    if not wanted:
        return [] if seen else ["no burning effects"]
    wrong = set(wanted) & seen if ended else set(wanted) - seen
    return [f"{effect:X} {'still visible' if ended else 'missing'}" for effect in sorted(wrong)]


def active_spells(effects):
    return [require(e.get("spell") if isinstance(e, dict) else None, "active spell", int)
            for e in require(effects, "active effects", list)]


def event_problems(row, kind, fields):
    start = require(row.get("since"), "event cursor", int)
    end = require(row.get("next"), "next event cursor", int)
    if end < start:
        raise Missing(f"event cursor reset from {start} to {end}")
    for event in require(row.get("events"), "events", list):
        require(event, "event", dict)
        if not start <= require(event.get("seq"), "event sequence", int) < end:
            raise Missing(f"event outside [{start}, {end})")
        if require(event.get("kind"), "event kind", str) == kind:
            if all(require(event.get(k), k, type(v)) == v for k, v in fields.items()):
                return []
    if require(row.get("truncated"), "event history completeness", bool):
        raise Missing(f"truncated history for {kind}")
    return [f"no {kind} with {fields}"]


def script_finished(row, prefix):
    if require(row.get("truncated"), "stack completeness", bool):
        raise Missing("truncated script stacks")
    frames = require(row.get("frames"), "script frames", list)
    return [f"still running {frame}" for frame in frames
            if require(frame, "script frame", str).lower().startswith(prefix.lower() + ".")]


def race(value, wanted, *, changed=False):
    if not require(value, "race", int):
        raise Missing("no race")
    if changed:
        return [] if value != wanted else [f"still race {wanted:X}"]
    return [] if value == wanted else [f"race {value:X}, expected {wanted:X}"]


def humans(races, beast):
    return [f"{who} {p}" for who, value in races.items() for p in race(value, beast, changed=True)]


def untouched(row, original):
    """The player who did not change. Its race, its own quest and its faction are separate leaks."""
    return (race(row.get("race"), original) + expected(row.get("running"), False, "PlayerWerewolfQuest running")
            + faction(row.get("rank"), False))


def faction(rank, member):
    return [] if (number(rank, "faction rank") >= 0) == member else [
        f"werewolf faction rank {rank}, expected {'membership' if member else 'no membership'}"]


def bolts(counts, instance, minimum, *, stopped=False):
    label = instance or "host"
    for game in ("host", "client"):
        for what in ("own", "relaunched"):
            key = f"{game} {what}"
            if require(counts.get(key), key, int) < 0:
                raise Missing(f"{key} counter reset")
    own = counts[f"{label} own"]
    problems = [] if own >= minimum else [f"{label} launched {own}, expected at least {minimum}"]
    if stopped:
        for source, other in (("host", "client"), ("client", "host")):
            sent, seen = counts[f"{source} own"], counts[f"{other} relaunched"]
            if sent != seen:
                problems.append(f"{source} launched {sent}, {other} replayed {seen}")
    return problems


def knocked(row, *, lying, alive=False):
    knock = require(row.get("knock"), "knock state", int)
    correct = 0 < knock <= 4 if lying else knock == 0
    problems = [] if correct else [f"knock {knock}, expected {'1 to 4' if lying else '0'}"]
    if alive:
        problems += expected(row.get("dead"), False, "dead")
    return problems


def opaque(row, hidden):
    problems = (expected(row.get("dead"), False, "dead") + expected(row.get("has_3d"), True, "3D")
                + expected(row.get("hidden"), require(hidden, "initial body visibility", bool), "body hidden"))
    if number(row.get("alpha"), "alpha") < 0.99:
        problems.append(f"alpha {row['alpha']}, expected at least 0.99")
    return problems


# Dawnguard.esm in slot 02. StartTracking equips the garment separately from the skin.
LORD, GARMENT = 0x0200283A, 0x02011A84
OBSERVER, STAGE = (400, 2048, 6978), (700, 2048, 6978)
GROUND, HOVER = "Ground_State_Cam", "LevitationBase_State"


def transformation(row):
    return expected(row.get("stage"), 10, "StartTracking stage") + script_finished(row, "DLC1VampireTransformVisual")


def vampire(rows, original, hall, state=None, ground=None):
    problems = []
    gaps = []
    for who in ("host", "guest", "copy"):
        actor = rows.get(who)
        if not isinstance(actor, dict):
            gaps.append(f"no {who} actor")
            continue
        lord = who != "host" and state is not None
        if who == "copy":
            view = require(actor.get("view"), "copy camera", dict)
            problems += expected(view.get("on_screen"), True, "copy on host screen")
        else:
            if "stage" not in actor:
                raise Missing(f"{who} quest stage")
            stage = 10 if lord else None
            if actor["stage"] != stage:
                problems.append(f"{who} stage {actor['stage']}, expected {stage}")
            mode = {GROUND: 1, HOVER: 2}[state] if lord else 0
            if number(actor.get("levitation"), f"{who} levitation") != mode:
                problems.append(f"{who} levitation {actor['levitation']}, expected {mode}")
        pos = point(actor.get("position"), f"{who} position")
        gap = math.dist(pos[:2], (OBSERVER if who == "host" else STAGE)[:2])
        if gap > 24:
            problems.append(f"{who} {gap:.1f} from mark, limit 24")
        problems += expected(actor.get("visible"), True, f"{who} visible")
        problems += expected(actor.get("cell"), hall, f"{who} cell")
        wanted = LORD if lord else original["host" if who == "host" else "guest"]
        problems += [f"{who} {p}" for p in race(actor.get("race"), wanted)]
        problems += expected(GARMENT in ids(actor.get("worn"), f"{who} equipment"), lord, f"{who} garment")
        if not lord or actor["race"] != LORD:
            continue
        if not isinstance(actor.get("states"), list):
            gaps.append(f"{who} active H2HBehavior unreadable")
        elif actor["states"] != [state]:
            problems.append(f"{who} active states {actor['states']}, expected {state}")
        if actor.get("foot") is None:
            gaps.append(f"{who} no drawn left foot")
        elif state == HOVER and ground is not None:
            before = ground.get(who, {})
            lift = (number(actor["foot"], "foot") - pos[2]
                    - (number(before.get("foot"), "standing foot") - point(before.get("position"))[2]))
            if lift <= 1:
                problems.append(f"{who} foot rose {lift:.2f} relative to actor, expected over 1")
        else:
            number(actor["foot"], f"{who} foot")
    return findings(problems, gaps)


def fresh(row, powers):
    problems = [f"{who} invalid starting race {value}" for who, value in row["races"].items()
                if not require(value, "original race", int) or value == LORD]
    return problems + [f"guest already knows {v:X}" for v in ids(row.get("spells"), "guest spells") if v in powers]


def staged(row, start, spot, ground):
    problems = (frames(row.get("frame"), start, 3) + expected(row.get("footing"), ground, "footing")
                + expected(row.get("jumping"), False, "jumping"))
    gap = math.dist(point(row.get("copy"))[:2], spot[:2])
    if gap >= 15:
        problems.append(f"copy {gap:g} from stage, expected under 15")
    return problems
