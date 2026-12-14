"""Native population, model, playback and retirement observations."""
import math

from . import Missing
from .inventory import point
from .session import differences, field

CREATED_ID = 0xFF000000
ORGNAR = 0x13486
CHICKEN = 0xFA6D9


def one(actors, field, value):
    if not isinstance(actors, list) or any(not isinstance(a, dict) or field not in a for a in actors):
        raise Missing(f"missing actor list or {field}")
    found = [actor for actor in actors if actor[field] == value]
    return found[0] if len(found) == 1 else None


def rendered(actor, mode):
    if actor is None:
        return False
    if "root" not in actor:
        raise Missing("missing actor root")
    if actor["root"] is not None:
        point(actor["root"], "actor root")
    return (field(actor, "mode", str) == mode and field(actor, "model", bool) and actor["root"] is not None
            and not field(actor, "dead", bool))


def representative(host, guest, owner):
    if (not rendered(owner, "local") or not owner["base"] or not owner["subject"]
            or one(host, "subject", owner["subject"]) != owner):
        return None
    copy = one(guest, "subject", owner["subject"])
    if (rendered(copy, "copy") and copy["ready"] and copy["registration"] and copy["base"] == owner["base"]
            and one(guest, "form", copy["form"]) == copy):
        return copy


def follows(owner, copy):
    return (copy and math.dist(point(copy.get("position"), "copy"), point(owner.get("position"), "owner")) < 8
            and math.dist(copy["root"], owner["root"]) < 12)


def playing(first, copy, seconds=0):
    return (copy and copy["subject"] == first["subject"] and copy["registration"] == first["registration"]
            and copy["graph_tick"] > first["graph_tick"] + seconds * 1000)


def moved(first, copy, target):
    return (playing(first, copy) and abs(copy["position"][0] - target) < 8
            and copy["root"][0] - first["root"][0] > 64)


def player_ready(actors, number):
    # PlayerSubject keeps players above placed references and below created subjects.
    return not player_problems(actors, number)


def innkeeper(host, guest):
    actor = representative(host, guest, one(host, "form", ORGNAR))
    if actor and actor["form"] == ORGNAR and actor["graph_tick"] > 0:
        return actor


def residents(actors):
    return {a["form"] for a in actors if a["form"] < CREATED_ID and rendered(a, "local")}


def adopted(host, guest):
    """A placed reference keeps its form. Distant actors can have a model without a running graph."""
    return {a["form"] for a in host if a["form"] < CREATED_ID
            and (copy := representative(host, guest, a)) and copy["form"] == a["form"]}


def describe(rows):
    parts = []
    for who, row in rows.items():
        actors = row["actors"]
        hidden = sum(a["mode"] == "hidden" for a in actors)
        ready = sum(a["mode"] == "copy" and a["ready"] for a in actors)
        parts.append(f"{who} actors={len(actors)} ready_copies={ready} hidden={hidden} "
                     f"changed_models={row.get('changed_models')} clips={row.get('pending_clips')} "
                     + (", ".join(f"{a['form']:08X}/{a['base']:08X} {a['mode']}" for a in actors)
                        if len(actors) <= 6 else ""))
        focus = [a for a in actors if a["form"] == ORGNAR or a["subject"] >> 32 == 1]
        focus += [a for a in actors if a["base"] == CHICKEN][:3]
        for a in focus:
            root = a["root"]
            parts.append(f"{a['form']:08X} {a['mode']} reg={a['registration']} ready={a['ready']} "
                         f"state={a.get('state')} x={a['position'][0]:.1f} root_x={round(root[0], 1) if root else None} "
                         f"sit={a['sit']} tick={a['graph_tick']}")
            for key, value in a.get("observed", {}).items():
                if value != a["expected"][key]:
                    parts.append(f"{key}={value} expected {a['expected'][key]}")
    return " | ".join(parts)


def interval(first, last, elapsed, frames, *, totals=False):
    """Count only encoded payloads. ENet's wire totals also include headers and retransmits."""
    payloads, callbacks = [], []
    for name, total in last["sent"].items():
        size = total - first["sent"].get(name, 0)
        if size:
            payloads.append(f"{name}={size if totals else size / elapsed:.0f}")
    for name, total in last["actor_calls"].items():
        calls = total["calls"] - first["actor_calls"][name]["calls"]
        ns = total["ns"] - first["actor_calls"][name]["ns"]
        callbacks.append(f"{name}={calls}")
        if calls:
            callbacks[-1] += f" ({calls / frames:.1f}/frame {ns / calls:.0f}ns/call {ns / frames / 1000:.2f}us/frame)"
    if not last["actor_calls"]:
        callbacks.append("actor timings and perf unavailable (profiler disabled)")
    return f"payload {'B' if totals else 'B/s'} {' '.join(payloads)} | {' '.join(callbacks)}"


def player_problems(actors, number):
    copy = one(actors, "subject", (1 << 32) | number)
    if not copy:
        return [f"expected one copy of player {number}"]
    problems = [] if rendered(copy, "copy") else ["player copy not rendered alive"]
    if not field(copy, "ready", bool) or not field(copy, "registration", int):
        problems.append(f"copy not ready, registration {copy.get('registration')}")
    if field(copy, "graph_tick", int) <= 0:
        problems.append("player graph not playing")
    # Observe() can be unavailable while a copy is still registering.
    keys = ("looks", "outfit", "hands", "state", "process")
    for key in keys:
        if key not in copy and problems:
            continue
        if not field(copy, key, bool):
            problems.append(f"player {number} {key} disagrees")
    for key, actual in copy.get("observed", {}).items():
        expected = copy.get("expected", {}).get(key)
        if actual != expected:
            problems.append(f"{key}={actual} expected {expected}")
    return problems


def players(host, guest, host_id, guest_id):
    return ([f"[host] {p}" for p in player_problems(host, guest_id)] +
            [f"[guest] {p}" for p in player_problems(guest, host_id)])


def before_join(host, guest):
    bird = one(guest, "base", CHICKEN)
    problems = []
    if not rendered(bird, "local") or bird["form"] < CREATED_ID:
        problems.append("expected one live spawned chicken on guest")
    if any(a["base"] == CHICKEN for a in host):
        problems.append("host already has a chicken")
    for who, rows in (("host", host), ("guest", guest)):
        if not rendered(one(rows, "form", ORGNAR), "local"):
            problems.append(f"[{who}] expected one live local Orgnar")
    return problems


def tracking(owner, copy, label):
    if not copy:
        return [f"{label}: no unique, live registered copy of the host's base"]
    problems = []
    for key, limit in (("position", 8), ("root", 12)):
        gap = math.dist(point(owner.get(key), "owner"), point(copy.get(key), "copy"))
        if gap >= limit:
            problems.append(f"{label} {key} gap {gap:.1f}, expected under {limit}")
    return problems


def inn_problems(host, guest, guest_only=None, *, first=None, target=None, seconds=0):
    """Only an in-place admission retains a known guest chicken and the solo model."""
    chicken = one(host, "base", CHICKEN)
    if first is None and not any(a["base"] == CHICKEN for a in host):
        raise Missing("[host] no spawned chicken to compare")
    bird = representative(host, guest, chicken)
    problems = tracking(chicken, bird, "chicken")
    others = [a for a in guest if a["base"] == CHICKEN and a is not bird]
    if guest_only is not None and one(guest, "form", guest_only) not in others:
        problems.append(f"no unique original chicken {guest_only:X}")
    for other in others:
        label = f"extra chicken {other['form']:08X} "
        problems += differences(other, dict(mode="hidden", subject=0, registration=0, model=False), label)
        if "root" not in other:
            raise Missing(label + "missing root")
        if other["root"] is not None:
            problems.append(label + "still has a root")
    if bird and min(chicken["form"], bird["form"]) < CREATED_ID:
        problems.append("chicken forms must both be temporary")

    owner = one(host, "form", ORGNAR)
    copy = representative(host, guest, owner)
    problems += tracking(owner, copy, "Orgnar")
    if not copy:
        return problems
    problems += differences(copy, dict(form=ORGNAR, sit=field(owner, "sit", int)), "Orgnar ")
    if guest_only is not None and copy.get("model_changed"):
        problems.append("Orgnar's model changed")
    if field(copy, "graph_tick", int) <= 0:
        problems.append("Orgnar has no playback")
    yaw = math.remainder(field(copy, "yaw", int, float) - field(owner, "yaw", int, float), math.tau)
    if abs(yaw) >= 0.1:
        problems.append(f"Orgnar yaw differs by {yaw:.3f} radians")
    for who, rows in (("host", host), ("guest", guest)):
        if not one(rows, "base", owner["base"]):
            problems.append(f"[{who}] expected one actor with Orgnar's base")
    if first:
        problems += differences(copy, {key: first[key] for key in ("base", "subject", "registration")}, "Orgnar ")
        if copy["graph_tick"] <= first["graph_tick"] + seconds * 1000:
            problems.append(f"Orgnar graph {first['graph_tick']} -> {copy['graph_tick']}, expected over {seconds}s")
        if target is not None:
            if abs(copy["position"][0] - target) >= 8:
                problems.append(f"Orgnar x={copy['position'][0]}, expected within 8 of {target}")
            shift = copy["root"][0] - first["root"][0]
            if shift <= 64:
                problems.append(f"Orgnar root moved {shift:.1f}, expected over 64")
    return problems


def inn(host, guest, guest_only):
    if not inn_problems(host, guest, guest_only):
        return one(guest, "form", ORGNAR)


def inn_model(row, registration, first):
    expected = dict(registration=registration)
    if first is not None:
        expected["model"] = first
    problems = differences(row, expected, "Orgnar ")
    if not problems and field(row, "model", int) <= 0:
        raise Missing("Orgnar has no model generation")
    return problems


def restoration(guest, original, guest_only, temporary):
    problems = []
    for actor in guest:
        form = actor["form"]
        if actor["mode"] != "local" or actor["subject"] or actor["registration"]:
            problems.append(f"{form:08X} was not restored to a local actor")
        elif form in temporary and (not isinstance(temporary, dict) or field(actor, "handle", int) == temporary[form]):
            problems.append(f"temporary copy {form:08X} survived as a local actor")
    for base, form in ((original["base"], ORGNAR), (CHICKEN, guest_only)):
        actor = one(guest, "base", base)
        if not rendered(actor, "local") or actor["form"] != form:
            problems.append(f"original {form:X} missing, duplicated or not live")
    return problems


def restored(guest, original, guest_only, temporary):
    return not restoration(guest, original, guest_only, temporary)


def busy(host, guest):
    shared = len(residents(host) & residents(guest))
    return [] if shared >= 20 else [f"only {shared} shared placed residents, expected 20"]


def market(host, guest, originals):
    copies = len(originals & adopted(host, guest))
    problems = [] if copies >= 20 else [f"only {copies} placed actors adopted, expected 20"]
    visible = [a["form"] for a in guest if a["mode"] != "copy" and a["model"]]
    if visible:
        problems.append(f"visible guest actors outside the copies: {visible}")
    return problems


def retirement(row, quick):
    remaining = field(row, "remaining", list)
    problems = [f"still in the form table: {remaining}"] if remaining else []
    if quick:
        if field(row, "first_copy", int) < CREATED_ID:
            problems.append(f"first copy {row['first_copy']:X} is not temporary")
        left, collected, frame = (field(row, k, int) for k in ("left_frame", "collected_frame", "frames"))
        if not 0 < left <= frame - 60:
            problems.append(f"need 60 frames after leaving at {left}, now {frame}")
        if not left < collected <= left + 2:
            problems.append(f"collected at {collected}, expected one or two frames after {left}")
    return problems


def released(sample, quick):
    return not retirement(sample, quick)


def interval_problems(first, last):
    if field(first, "player_id", int) and (first["player_id"] != field(last, "player_id", int)
                                         or field(first, "world", int) != field(last, "world", int)):
        return ["session changed during measurement"]
    for key in ("heartbeat_ms", "frames", "frame_ms", "wire"):
        start, end = field(first, key, int), field(last, key, int)
        if end < start or (key != "wire" and end == start):
            raise Missing(f"invalid measurement interval for {key}: {start} -> {end}")
    return []


def interior(row):
    if field(row, "after", int) <= field(row, "before", int):
        return [f"no interior load observed during the Bannered Mare trip: {row}"]
    return []


def solo_state(row, *, cell=None):
    problems = differences(row, dict(player_id=0, loaded=True, state="idle" if cell else "disconnected"))
    if cell:
        if field(row, "command", str).lower() != f"coc {cell}".lower():
            problems.append(f"started with {row['command']!r}, expected coc {cell}")
    else:
        problems += differences(row, dict(online=False, active=False))
    return problems


def sample_problems(rows, solo):
    expected = dict(player_id=0, state="idle") if solo else dict(playing=True)
    return [p for who, row in rows.items() for p in differences(row, expected, f"[{who}] ")]


def replaced(first, current):
    if not current:
        return []
    return [f"Orgnar {key} changed from {first[key]} to {current[key]}" for key in ("subject", "registration")
            if current.get(key) and current[key] != first[key]]


def census(row):
    """Retain comparison fields, leaving the full combat and profiler records out of steps."""
    actors = []
    for actor in field(row, "actors", list):
        for name in ("form", "base", "subject", "registration", "graph_tick", "sit"):
            field(actor, name, int)
        for name in ("model", "ready", "dead"):
            field(actor, name, bool)
        field(actor, "mode", str)
        if "root" not in actor:
            raise Missing(f"missing root for {actor['form']:X}")
        point(actor.get("position"), "actor position")
        keys = ("form", "handle", "base", "subject", "registration", "graph_tick", "sit", "mode", "model", "root", "position",
                "dead", "ready", "yaw", "model_changed", "looks", "outfit", "hands", "state", "process", "observed", "expected")
        actors.append({key: actor[key] for key in keys if key in actor})
    return dict(actors=actors, changed_models=row.get("changed_models"), pending_clips=row.get("pending_clips"))
