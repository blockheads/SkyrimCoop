"""Rider, horse and movement checks for the round trips and recorded verbs."""
import math

from . import Missing, compare_each
from .inventory import number, point
from .riders import RideReport, bad_clip_spans, step_limit
from .session import differences, field
from .terrain import STOP_DISTANCE

SCREENS = ("host", "guest")
# What a landed blow plays on its victim's graph.
REACTIONS = frozenset(("staggerStart", "recoilStart", "recoilLargeStart", "StaggerPlayer"))


def party_horse(row, owner):
    rank = field(row, "rank", int)
    unranked = [f"PlayerHorseFaction rank {rank}, expected at least 1"] if rank < 1 else []
    return differences(row, {"owner": owner}) + unranked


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


def followed_everywhere(rows, driver):
    """Both games name the driver's game as the one that moves the horse."""
    return [issue for who in SCREENS for issue in mounted(rows[who], who, driver)]


def returned_to_host(rows):
    return [f"[{who}] {issue}" for who in SCREENS for issue in dismounted(rows[who], who)]


def while_riding(problems, subject, driver):
    # Keep the original guest comparison on both rides and compare the host rider on its own ride too.
    return [p for p in problems if f", sid {subject}]" in p or "[client 00000014," in p
            or (driver == "host" and "[host 00000014," in p)]


def arrived(rows, limit):
    """One horse beside its rider on each game, with both games agreeing whether the rider is still in the saddle."""
    def on_screen(who):
        row = rows[who]
        absent = [f"[{who}] {name} absent after travel" for name in ("horse", "rider") if row[name] is None]
        if absent:
            return absent
        gap = math.dist(position(row["horse"], "horse"), position(row["rider"], "rider"))
        problems = [] if gap <= limit else [f"[{who}] horse {gap:.0f} units from its rider, expected at most {limit}"]
        return problems + differences(row, dict(shown=1), f"[{who}] horses ") + differences(
            row["horse"], dict(ridden=field(row["rider"], "riding", bool)), f"[{who}] horse ")

    def same_seat(_):
        riding = {who: field(rows[who]["rider"], "riding", bool) for who in SCREENS if rows[who]["rider"]}
        return [f"the games disagree whether the rider is mounted: {riding}"] if len(set(riding.values())) > 1 else []

    return compare_each((*SCREENS, "both"), lambda who: same_seat(who) if who == "both" else on_screen(who))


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


def seats_replaced(before, rows):
    """A rider who stays aboard keeps the same native seat. Zero is no seat, not another one."""
    problems = []
    for who, row in rows.items():
        for player, rider in row["riders"].items():
            old = before[who]["riders"].get(player, {}).get("serial")
            if old and rider["serial"] and rider["serial"] != old:
                problems.append(f"[{who}] rider {player} seat replaced")
    return problems


def horses_ridden(start, rows, least):
    return [f"[{who}] horse {issue}" for who in SCREENS
            for issue in distance_ridden(position(rows[who]["horse"], who), position(start[who]["horse"], who), least)]


def horses_crossed(start, rows):
    return [f"[{who}] horse {issue}" for who in SCREENS
            for issue in crossed(position(rows[who]["horse"], who), position(start[who]["horse"], who))]


def horse_moved(first, rows, *, horizontal=False):
    axes = 2 if horizontal else 3
    return any(math.dist(position(rows[who]["horse"], who)[:axes], position(first[who]["horse"], who)[:axes])
               >= STOP_DISTANCE for who in SCREENS)


def beside(row, number, gap):
    """The checked placement can choose another clear bearing at the same distance. A guest that joined inside the
    host's horse leaves it sliding up to 17 units as it steps out (native-mounted-join 20261220-125814: 119.5 for 130,
    20261217: 146.1). The crosshair's own check says whether it stands close enough to ride."""
    player = field(field(row, "riders", dict), number, dict)
    off = math.dist(position(player, "player")[:2], position(row["horse"], "horse")[:2])
    problems = [] if abs(off - gap) < 20 else [f"{off:.1f} units from the horse, expected about {gap}"]
    return problems + differences(row, dict(first_person=True))


def offers_ride(row):
    return differences(row, dict(target=field(row["horse"], "form", int), ride_prompt=True))


def ready_to_exit(row):
    target = field(row, "target", int)
    problems = [] if target in (0, row["horse"]["form"]) else [f"crosshair on {target:X}"]
    return problems + differences(row, dict(mount_camera=True))


def camera_still(row):
    gap = math.dist(*(point(field(row[when], "eye"), "eye") for when in ("before", "now")))
    return [] if gap < 1 else [f"camera moved {gap:.1f} units, expected under 1"]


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


STALL = 0.06  # seconds: a frame this long shows the place it began with, and the next frame shows the rest
SLOW = 0.045  # two of these within STALLED_FRAMES fall behind like one stall (60, 54, 18 and 49 ms, 2026-12-18)
STALLED_FRAMES = 4
GALLOP = 700.0  # units a second, for a stalled frame and the next together (measured: 479 and 595, the driver's 600)


def after_stall(track, index):
    """This step only catches up with a game still stalled in the frame before: the whole way since the stall began, or
    since the first of several slow frames, is an ordinary gallop. An even frame in between ends the excuse."""
    def seconds(frame):
        return (track[frame][0] - track[frame - 1][0]) / 1e6

    if index < 2 or seconds(index - 1) <= SLOW:
        return False
    slow = [frame for frame in range(max(1, index - STALLED_FRAMES), index) if seconds(frame) > SLOW]
    if len(slow) < 2 and seconds(index - 1) <= STALL:
        return False
    began = slow[0]
    way = sum(math.dist(track[frame - 1][1], track[frame][1]) for frame in range(began, index + 1))
    return way <= GALLOP * (track[index][0] - track[began - 1][0]) / 1e6


def check_steps(report, label, track, began, most, snap, pop):
    snaps = []
    for index, ((previous, start), (now, end)) in enumerate(zip(track, track[1:]), 1):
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
        if after_stall(track, index):
            report.notes.append(f"after a stalled frame: {detail}")
        elif moved <= snap and (not snaps or (pop and len(snaps) == 1 and now - snaps[0] <= pop * 1e6)):
            snaps.append(now)
            report.notes.append(f"allowed snap: {detail}")
        else:
            report.failures.append(detail)


def blow_passed(row):
    """Regeneration may raise the guest's health. Any loss is a blow from its own horse."""
    before, now = number(row["before"], "health before the swings"), number(row["health"], "guest health")
    problems = [f"guest health {before:.1f} -> {now:.1f}"] if before - now >= 0.1 else []
    if field(row, "synced", bool):
        problems.append("a kill move paired the host with its own passenger")
    return problems


def no_reaction(rows):
    """The recorder names every watched actor at least once. Silence about one is a gap."""
    def graph(who):
        if not field(rows[who], "entries", int):
            raise Missing(f"no animation entries for the {who}")
        return [f"{who} played {event}" for event in field(rows[who], "events", list) if event in REACTIONS]

    return compare_each(("guest", "guest copy"), graph)


def alive_aboard(actor):
    return (differences(field(actor, "state", dict), dict(dead=False), "guest ")
            + differences(field(actor, "placement", dict), dict(riding=True), "guest "))


def trap_laid(row, limit):
    """The trap lies on the horse's path in both games, and laying it did not spring it on the host."""
    def placed(who):
        gap = math.dist(point(row["trap"].get(who), f"{who} trap")[:2], point(row["spot"], "spot")[:2])
        return [] if gap <= limit else [f"[{who}] trap {gap:.0f} units off the path, expected at most {limit}"]

    sprung = [f"the trap already hit the host {row['host_hits']}"] if field(row, "host_hits", list) else []
    return compare_each(("sprung", *SCREENS), lambda who: sprung if who == "sprung" else placed(who))
