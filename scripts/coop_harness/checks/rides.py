"""Rider, horse and movement checks for the round trips and recorded verbs."""
import math

from . import Missing
from .inventory import point
from .riders import RideReport, bad_clip_spans, step_limit
from .session import differences, field
from .travel import cell

SCREENS = ("host", "guest")


def party_horse(row, owner):
    rank = field(row, "rank", int)
    return differences(row, {"owner": owner}) + ([f"PlayerHorseFaction rank {rank}, expected at least 1"] if rank < 1 else [])


def prompt(text, word, *, offered=True):
    if not isinstance(text, str):
        raise Missing("no activation text")
    if (word in text) == offered:
        return []
    return [f"prompt {text!r} should {'offer' if offered else 'omit'} {word!r}"]


def clear_target(row):
    target = field(row, "crosshair", int)
    return [] if target == 0 or target in row["ridden"] else [f"crosshair on {target:X}"]


def seated(row):
    synced = {f"horse {form} bIsSynced": value for form, value in field(row, "synced", dict).items()}
    expected = dict(riding=True, changing=False, sit=3)
    problems = differences({**row, **synced}, {**expected, **dict.fromkeys(synced, False)})
    if not synced:
        problems.append("no ridden horse")
    return problems


def off(row):
    return differences(row, dict(riding=False, changing=False, sit=0))


def riding(row):
    field(row, "riding", bool)
    return []


def actor_problems(actor, label, **expected):
    if actor is None:
        return [f"{label} absent"]
    return differences(actor, expected, f"{label} ")


def mounted(row, screen, driver):
    """NPC registration stays on the host. The driver takes the horse's graph and movement."""
    local = screen == driver
    problems = actor_problems(row["rider"], f"[{screen}] rider", riding=True)
    problems += actor_problems(row["horse"], f"[{screen}] horse", role="own" if screen == "host" else "copy",
                               ridden=True)
    if row["horse"] is not None:
        problems += differences(row, dict(writer="owner" if local else "copy"), f"[{screen}] horse ")
    return problems


def handed_back(row, screen):
    expected = dict(role="own", ridden=False) if screen == "host" else dict(role="copy")
    problems = actor_problems(row["horse"], f"[{screen}] horse", **expected)
    if row["horse"] is not None:
        problems += differences(row, dict(writer="owner" if screen == "host" else "copy"), f"[{screen}] horse ")
    return problems


def dismounted(row, screen, *, observer=False):
    problems = handed_back(row, screen)
    problems += actor_problems(row["rider"], "rider copy" if observer else "rider", riding=False)
    return problems


def while_riding(problems, subject, driver):
    # Keep the original guest comparison on both rides and compare the host rider on its own ride too.
    return [p for p in problems if f", sid {subject}]" in p or "[client 00000014," in p
            or (driver == "host" and "[host 00000014," in p)]


def arrived(row):
    if row["horse"] is None:
        return ["ridden horse absent after travel"]
    rider = cell(row["rider"].get("cell"), "player cell")
    horse = cell(row["horse"].get("cell"), "horse cell")
    return [] if horse == rider else [f"horse cell {horse:X}, rider cell {rider:X}"]


def roles(rows, owner):
    return [issue for who in SCREENS
            for issue in actor_problems(rows[who]["horse"], f"[{who}] horse", role="own" if who == owner else "copy")]


def passenger(rows, who):
    problems = []
    for screen in SCREENS:
        row = rows[screen]
        rider = row["player" if screen == who else "copy"]
        problems += actor_problems(rider, f"[{screen}] {who} passenger", riding=True, sit=3)
        problems += actor_problems(row["horse"], f"[{screen}] horse", ridden=True)
    return problems


def position(actor, label):
    return point(field(actor, "position"), label)


def copies_ready(rows):
    problems = []
    for here, other in (("host", "guest"), ("guest", "host")):
        copy = rows[here]["copy"]
        if copy is None:
            problems.append(f"[{here}] no copy of {other}")
        elif not field(copy, "riding", bool):
            gap = math.dist(position(copy, f"[{here}] copy"), position(rows[other]["player"], other))
            if gap > 20:
                problems.append(f"[{here}] copy {gap:.1f} units from {other}, expected at most 20")
    return problems


def with_horse(rows, within):
    problems = []
    aboard = False
    for who in SCREENS:
        copy, horse = rows[who]["copy"], rows[who]["horse"]
        if copy is None:
            problems.append(f"[{who}] rider copy absent")
        elif field(copy, "riding", bool):
            aboard = True
            if horse is None:
                problems.append(f"[{who}] horse absent")
                continue
            gap = math.dist(position(copy, "rider")[:2], position(horse, "horse")[:2])
            if gap > within:
                problems.append(f"[{who} {copy['form']:X}] {gap:.1f} units from its horse, expected at most {within}")
    return problems if aboard else problems + ["neither copy rides the horse"]


def identity(actor):
    result = {name: field(actor, name, int) for name in ("form", "subject", "life")}
    if result["subject"] == -1:
        raise Missing(f"actor {result['form']:X} has no session identity")
    return result


def drive_start(rows, driver):
    problems = []
    for who in SCREENS:
        horse = rows[who]["horse"]
        if horse is None:
            problems.append(f"[{who}] horse absent")
        else:
            identity(horse)
            position(horse, f"[{who}] horse")
        for key in ("player", "copy"):
            rider = rows[who][key]
            if rider is None:
                problems.append(f"[{who}] {key} absent")
            elif field(rider, "riding", bool):
                identity(rider)
            elif key == ("player" if who == driver else "copy"):
                problems.append(f"[{who}] {driver} driver off the horse")
    return problems


def lost_riders(before, rows):
    problems = []
    for who in SCREENS:
        for key in ("player", "copy", "horse"):
            actor = before[who][key]
            if key != "horse" and not actor["riding"]:
                continue
            expected = identity(actor)
            expected["ridden" if key == "horse" else "riding"] = True
            problems += actor_problems(rows[who][key], f"[{who}] {key}", **expected)
    return problems


def driven(before, rows, least):
    problems = []
    for who in SCREENS:
        horse = rows[who]["horse"]
        if horse is None:
            problems.append(f"[{who}] horse absent")
            continue
        gap = math.dist(position(horse, who), position(before[who]["horse"], who))
        if gap < least:
            problems.append(f"[{who}] horse moved {gap:.1f} units, expected at least {least}")
    return problems


def still(row):
    gap = math.dist(point(row["before"], "before"), point(row["after"], "after"))
    return [] if gap < 2 else [f"moved {gap:.1f} units in 0.3 s, expected under 2"]


def landed(row, ground):
    if row["before"] is None:
        return ["waiting for another position"]
    problems = still(row)
    if abs(row["after"][2] - ground) >= 60:
        problems.append(f"standing at height {row['after'][2]:.1f}, horse at {ground:.1f}, expected under 60 apart")
    return problems


def nearby(rows, limit):
    gap = math.dist(*(point(rows[who], who) for who in SCREENS))
    return [] if gap < limit else [f"{gap:.1f} units apart, expected under {limit}"]


def followed(row):
    if row["horse"] is None:
        return ["observer's horse absent"]
    gap = math.dist(position(row["horse"], "horse")[:2], point(row["rider"], "rider")[:2])
    return [] if gap < 200 else [f"observer's horse {gap:.1f} units from rider, expected under 200"]


def distance_ridden(row, start, least):
    gap = math.dist(point(row, "current position")[:2], point(start, "start")[:2])
    return [] if gap >= least else [f"rode {gap:.1f} units, expected at least {least}"]


def grid(at):
    return [math.floor(x / 4096) for x in point(at, "rider")[:2]]


def crossed(at, start):
    here = grid(at)
    return [] if here != grid(start) else [f"still in exterior grid {here} at {at}"]


def border_routes(start):
    """Take the shortest clear route that reaches 200 units past a cell edge."""
    routes = []
    for bearing in range(0, 360, 45):
        angle = math.radians(bearing)
        limits = []
        for coordinate, step in zip(start[:2], (math.sin(angle), math.cos(angle))):
            if abs(step) > 0.001:
                edge = (math.floor(coordinate / 4096) + (1 if step > 0 else 0)) * 4096
                limits.append((edge - coordinate) / step)
        routes.append((min(limits) + 200, bearing))
    return sorted(routes)


def smooth_riders(forms, bodies, events, most=40.0, snap=0.0, forbid=(), pop=0.0):
    """Replay the recorded passenger boarding or paired exit, including both copies."""
    report = RideReport()
    for who in SCREENS:
        tracks = {form: [] for form in forms.get(who, [])}
        if len(tracks) != 2 or 0x14 not in tracks:
            report.missing.append(f"[{who}] need both player identities")
        identities = {}
        for row in bodies.get(who, []):
            try:
                form = field(row, "id", int)
                if form not in tracks:
                    continue
                at = row.get("pelvis") or row.get("position_3d")
                tracks[form].append((field(row, "t", int), point(at, f"{form:X} body")))
                identity = tuple(field(row, key, int) for key in ("world", "subject", "actor_life"))
                if identities.setdefault(form, identity) != identity:
                    report.failures.append(f"[{who} {form:X}] rider replaced: {identities[form]} -> {identity}")
                    tracks[form].pop()
                    break
            except Missing as error:
                report.missing.append(f"[{who}] {error}")
        clips = []
        for row in events.get(who, []):
            try:
                kind = field(row, "kind", str)
                if kind not in ("graph", "input", "clips"):
                    continue
                actor = field(row, "actor", int)
                if actor not in tracks:
                    continue
                if kind == "clips":
                    field(row, "t", int)
                    field(row, "clips", list)
                    for detail in field(row, "detail", dict).values():
                        field(detail, "loaded", bool)
                    clips.append(row)
                elif forbid and field(row, "event", str) in forbid and (kind == "graph" or field(row, "taken", bool)):
                    report.failures.append(f"[{who} {actor:X}] played {row['event']}")
            except Missing as error:
                report.missing.append(f"[{who}] {error}")
        report.failures += bad_clip_spans(who, clips)
        began = min((track[0][0] for track in tracks.values() if track), default=0)
        for form, track in tracks.items():
            label = f"[{who} {form:X}]"
            if not any(row["actor"] == form for row in clips):
                report.missing.append(f"{label} no clip observations")
            if len(track) < 2:
                report.missing.append(f"{label} fewer than two body samples")
            check_steps(report, label, track, began, most, snap, pop)
        if len({tuple(t for t, _ in track) for track in tracks.values()}) > 1:
            report.missing.append(f"[{who}] a body is missing from a frame")
    report.missing = list(dict.fromkeys(report.missing))
    return report


def check_steps(report, label, track, began, most, snap, pop):
    snaps = []
    for (previous, start), (now, end) in zip(track, track[1:]):
        if now <= previous:
            report.missing.append(f"{label} body time did not advance")
            continue
        seconds = (now - previous) / 1e6
        moved = math.dist(start, end)
        limit = step_limit(seconds, most)
        if moved <= limit:
            continue
        detail = (f"{label} jumped {moved:.1f} units (height {end[2]-start[2]:+.1f}) in "
                  f"{seconds*1000:.1f} ms at {(now-began)/1e6:.3f} s, limit {limit:.1f}")
        if moved <= snap and (not snaps or (pop and len(snaps) == 1 and now - snaps[0] <= pop * 1e6)):
            snaps.append(now)
            report.notes.append(f"allowed snap: {detail}")
        else:
            report.failures.append(detail)
