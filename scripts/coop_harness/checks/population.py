"""Native population, model, playback and retirement observations."""
import math
import re

from . import Missing, compare_each
from .inventory import point
from .session import differences, field

CREATED_ID = 0xFF000000
ORGNAR, DELPHINE = 0x13486, 0x13485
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


def busy(host, guest):
    shared = len(residents(host) & residents(guest))
    return [] if shared >= 20 else [f"only {shared} shared placed residents, expected 20"]


def visible_locals(guest):
    extra = [f"{a['form']:08X}" for a in guest if a["mode"] != "copy" and a["model"]]
    return [f"visible guest actors outside the copies: {', '.join(extra)}"] if extra else []


def market(host, guest, originals):
    copies = len(originals & adopted(host, guest))
    problems = [] if copies >= 20 else [f"only {copies} placed actors adopted, expected 20"]
    return problems + visible_locals(guest)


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


def placed_npcs(host, guest):
    """Each placed NPC the host draws has one copy on the same reference, and nobody else is visible on the guest.
    A leveled NPC's base is made in play, so its name and level are compared instead."""
    leveled = {a["form"] for a in host if a["base"] >= CREATED_ID}
    placed = residents(host) - leveled
    if not placed:
        raise Missing("[host] draws no placed NPC")
    lost = sorted(placed - adopted(host, guest))
    problems = [f"no guest copy of {', '.join(f'{form:08X}' for form in lost)}"] if lost else []
    return problems + visible_locals(guest)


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
    def compare(item):
        who, actors, other = item
        return [f"[{who}] {p}" for p in player_problems(actors, other)]

    return compare_each((("host", host, guest_id), ("guest", guest, host_id)), compare)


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


def inn_problems(host, guest, *, first=None, target=None, seconds=0):
    """The guest shows the host's chicken and Orgnar once. Its own chicken may remain, hidden and without a model."""
    chicken = one(host, "base", CHICKEN)
    if first is None and not any(a["base"] == CHICKEN for a in host):
        raise Missing("[host] no spawned chicken to compare")
    bird = representative(host, guest, chicken)
    problems = tracking(chicken, bird, "chicken")
    others = [a for a in guest if a["base"] == CHICKEN and a is not bird]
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
        elif form in temporary and field(actor, "handle", int) == temporary[form]:
            problems.append(f"temporary copy {form:08X} survived as a local actor")
    for base, form in ((original["base"], ORGNAR), (CHICKEN, guest_only)):
        actor = one(guest, "base", base)
        if not rendered(actor, "local") or actor["form"] != form:
            problems.append(f"original {form:X} missing, duplicated or not live")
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


def solo_state(row, *, cell=None):
    problems = differences(row, dict(player_id=0, loaded=True, state="idle" if cell else "disconnected"))
    if cell:
        if field(row, "command", str).lower() != f"coc {cell}".lower():
            problems.append(f"started with {row['command']!r}, expected coc {cell}")
    else:
        problems += differences(row, dict(online=False, active=False))
    return problems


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


LOAD_WINDOW_MS = 5000  # a copy whose owner's first place has not come yet, this soon after a load, is the load's


STOPPED_REPORT_MS = 500  # party-quick-travel, 2026-12-18: the host's pose followed its restart by 290 ms.


DEADLINE_MS = 1000  # HoldFirstFrame
REVEAL_PLACES = re.compile(r"\((\d+) ms after its model, (\d+) ms when last checked, hidden NPC, "
                           r"outside [1-9A-F][0-9A-F]*, the player inside [1-9A-F][0-9A-F]*\)")


def behind_a_door(reason, told):
    """An outdoor NPC, hidden until its first overdue check, which found the player indoors (testing.md)."""
    ages = REVEAL_PLACES.fullmatch(told)
    return bool(reason == "pose" and ages and 0 < int(ages[2]) < DEADLINE_MS <= int(ages[1]))


LINE_SLACK = 2  # updates around the ask and the finish in which Skyrim's file line may serve nobody
OWN_READ = 5  # updates a copy with nothing ahead took to get its own files, at most (dialogue-mouse-picks-jail, 051329)


def in_the_file_line(when, copy, reason, told, waits):
    """How long this late pose waited for its turn in Skyrim's one-load-per-update file line (63980), else None.
    Only its last wait counts, so asking late or twice, or getting ready late after its files, still uses up the second."""
    age = re.match(r"\((\d+) ms after its model", told)
    if reason != "pose" or not age:
        return None
    placed = when - int(age[1])
    mine = [w for w in waits if w["copy"] == int(copy, 16) and w["asked"] <= when
            and (not w["finished"] or w["finished"] > placed)]
    if not mine or any(not w["finished"] or not w["ready"] for w in mine):
        return None
    last = max(mine, key=lambda w: w["finished"])
    waited = last["finished"] - max(last["asked"], placed)
    own = last["ready"] - placed - waited
    moved = last["passed_over"] <= LINE_SLACK and last["updates"] <= last["served"] + OWN_READ
    return waited if moved and own <= DEADLINE_MS else None


def describe_waits(reveals, waits):
    """Each late copy's file waits in ms from being shown, for the run's log."""
    lines = []
    for when, copy, reason, told in reveals:
        age = re.match(r"\((\d+) ms after its model", told)
        mine = [w for w in waits if w["copy"] == int(copy, 16) and w["asked"] > when - 10_000]
        rows = [", ".join([f"{key} {w[key] - when:+d}" if w[key] else f"not {key}" for key in ("asked", "finished", "ready")]
                          + [f"{w['ahead']} ahead", f"{w['served']} served first", f"{w['updates']} updates", f"passed over {w['passed_over']}"])
                for w in mine]
        lines.append(f"{copy} shown at 0 waiting for {reason}, in place -{age[1] if age else '?'}: "
                     + (" | ".join(rows) or "no file wait"))
    return lines


def late_reveals(who, count, reveals, loads, *, host_stop=None, waits=()):
    """What this run's late copies (the last `count`) say: notes on those late at a load, a deliberate host stop,
    behind a door or in the file line, and the copies that are plainly late."""
    counted = reveals[-count:] if count else []
    notes, after_load, indoors, in_line, late = [], [], [], [], []
    for when, copy, reason, told in counted:
        if (host_stop and copy == host_stop[2] and reason in ("pose", "position")
                and host_stop[0] <= when <= host_stop[1] + STOPPED_REPORT_MS):
            notes.append(f"guest showed the stopped host's copy {copy} waiting for {reason} at {when} "
                         f"({when - host_stop[1]:+d} ms from resume, stop {host_stop[0]} to {host_stop[1]})")
        elif reason == "position" and any(0 <= when - load <= LOAD_WINDOW_MS for load in loads):
            after_load.append(copy)
        elif len(counted) == count and behind_a_door(reason, told):
            indoors.append(copy)
        elif (waited := in_the_file_line(when, copy, reason, told, waits)) is not None:
            in_line.append(f"{copy} {waited} ms")
        else:
            late.append(f"{copy} after {reason}")
    late += ["one no longer in the log"] * (count - len(counted))
    for copies, text in ((after_load, f"{who} showed {len(after_load)} copies after a load before their place came: "),
                         (indoors, f"{who}'s player had gone inside before {len(indoors)} outdoor NPCs could be shown unposed: "),
                         (in_line, f"{who} had {len(in_line)} late copies ready within a second of their own time, after "
                                   "waiting in Skyrim's file line: ")):
        if copies:
            notes.append(text + ", ".join(copies))
    return notes, late