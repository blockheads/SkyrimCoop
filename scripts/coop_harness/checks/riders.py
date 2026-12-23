"""Evaluate boarding and dismounts from captured frames, independently on the two games."""
import math
from dataclasses import dataclass, field
from itertools import pairwise
from statistics import median

from .mounts import MAX_SIDEWAYS, PLAYERS

STEP_FLOOR = 40.0
SEAT_RISE_LIMIT = 10.0  # Same allowance as a stopped horse's total displacement.
MIN_STANDING_HEIGHT = 40.0  # Pelvis above root. Riverwood measured 0 seated and 68–71 standing.
FOOT_REACH = 32.0  # Skyrim lowers a standing body up to this far to put its feet on a slope (43690).
FIRST_PERSON, RETURN_TO_PLAYER = 0, 6  # TESCameraState


@dataclass
class RideReport:
    failures: list[str] = field(default_factory=list)
    missing: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)


def step_limit(seconds, most=STEP_FLOOR):
    """The existing riders_smooth limit. Neither boarding exception applies on exit."""
    return max(most, 1500.0 * seconds)


def bad_clip_spans(name, clips, longest=0.1):
    """Each actor's span of samples with no clip playing or clips not loaded (a T-pose) lasting longest seconds or
    more, or still bad at the trace's end: one problem each."""
    problems, bad = [], {}  # actor -> (since, what), kept from its first bad sample until a good one
    for entry in clips:
        if entry.get("kind") != "clips":
            continue
        actor = entry["actor"]
        unloaded = [clip for clip, detail in (entry.get("detail") or {}).items() if not detail.get("loaded")]
        if unloaded or not entry.get("clips"):
            bad.setdefault(actor, (entry["t"], f"clips not loaded {unloaded}" if unloaded else "no clip playing"))
        elif (since := bad.pop(actor, None)) and (entry["t"] - since[0]) / 1e6 >= longest:
            problems.append(f"[{name} {actor:X}] {since[1]} for {(entry['t'] - since[0]) / 1e6:.2f} s")
    return problems + [f"[{name} {actor:X}] {what} to the end" for actor, (_, what) in bad.items()]


def stands_with(owner, copy, within):
    """The copy may stand lower on a slope: a player in first person shows no body for Skyrim to lower."""
    return math.dist(owner[:2], copy[:2]) <= within and -within <= owner[2] - copy[2] <= max(within, FOOT_REACH)


def drawn(row):
    # BodyTrace samples this root and the pelvis together. The actor's frustum bit can be stale.
    return not row["flags_3d"] & (1 << 20)  # NiAVObject::kNotVisible


def climb_mark(frames, events, form, pressed):
    """Skyrim places the driver beside the horse just as HorseEnter starts on the owner's game."""
    start = next((e["t"] for e in events if e.get("actor") == form and e["kind"] == "pos"
                  and e["t"] >= pressed and e["sit"] == 2), None)
    if start is None:
        return None
    for a, b in pairwise(row for row in frames if row["id"] == form):
        if not pressed <= b["t"] <= start + 50_000 or not all("position_3d" in row and "flags_3d" in row
                                                             and drawn(row) for row in (a, b)):
            continue
        before, after = a["position_3d"], b["position_3d"]
        if step_limit((b["t"] - a["t"]) / 1e6) < math.dist(before[:2], after[:2]) <= 220:
            return before, after
    return None


def seat_lift(events, horse, pressed):
    """Skyrim starts a climb at the height of the horse's feet and ends it at its controller's. A slope parts the two."""
    before = [e for e in events if e.get("actor") == horse and e["kind"] == "pos" and e["t"] <= pressed]
    return before[-1]["controller"]["at"][2] - before[-1]["pos"][2] if before else 0.0


def matches_mark(mark, previous, current):
    # Use the same 12-unit root agreement as the approach. A vertical jump is a separate fault.
    return ("position_3d" in previous and "position_3d" in current
            and stands_with(mark[0], previous["position_3d"], 12) and math.dist(mark[1], current["position_3d"]) < 12)


def check_steps(report, label, frames, pressed, *, passenger_boarding=False, mark=None, seat=None):
    """Keep each jump in order. On a clean track show the step closest to its limit. seat: when the driver sits, and how
    far that one step lifts them."""
    worst, snaps = None, []
    for previous, current in pairwise(frames):
        seconds = (current["t"] - previous["t"]) / 1e6
        moved = math.dist(previous["pelvis"], current["pelvis"])
        limit = step_limit(seconds)
        if seat and previous["t"] < seat[0] <= current["t"]:
            limit = max(limit, seat[1] + 12)
        at = (current["t"] - pressed) / 1e6
        dz = current["pelvis"][2] - previous["pelvis"][2]
        detail = (f"{label} pelvis step {moved:.1f} (height {dz:+.1f}) in "
                  f"{seconds * 1000:.1f} ms at {at:+.3f}s, limit {limit:.1f}")
        if not drawn(previous) or not drawn(current):
            if moved > limit:
                report.notes.append(f"off screen, unverified: {detail}")
            continue
        if moved > limit:
            # Same instant-seat allowance as party-shares-a-horse. No climbing clip is expected.
            if (mark and not snaps and current["t"] >= pressed and abs(dz - (mark[1][2] - mark[0][2])) <= limit
                    and matches_mark(mark, previous, current)):
                snaps.append(current["t"])
                report.notes.append(f"driver moved to owner's climb mark: {detail}")
            elif (passenger_boarding and moved <= 220 and current["t"] >= pressed
                    and (not snaps or (len(snaps) == 1 and current["t"] - snaps[0] <= 50_000))):
                snaps.append(current["t"])
                report.notes.append(f"passenger seated instantly: {detail}")
            else:
                report.failures.append(detail)
        if worst is None or moved - limit > worst[0]:
            worst = (moved - limit, detail)
    if worst and worst[0] <= 0:
        report.notes.append(worst[1])


def range_excess(owner, copy):
    """Signed distance outside the owner's range for each copy sample. Playback may be delayed."""
    if not owner or not copy:
        raise ValueError("range needs both tracks")
    low, high = min(owner), max(owner)
    return [value - min(high, max(low, value)) for value in copy]


def compare_paths(report, player, tracks, pressed, *, boarding):
    other = "guest" if player == "host" else "host"
    owner, copy = tracks[player], tracks[other]
    if copy["hidden_landing"]:
        if not owner["last"] or not copy["last"]:
            report.missing.append(f"[{other}] {player} missing final actor position")
        elif (gap := math.dist(owner["last"], copy["last"])) >= 10:
            report.failures.append(f"[{other}] {player} hidden landing {gap:.1f} units from owner, expected <10")
    for axis in ("height", "distance"):
        offsets = range_excess(owner[axis], copy[axis])
        index = max(range(len(offsets)), key=lambda i: abs(offsets[i]))
        at = (copy["frames"][index][1] - pressed) / 1e6
        # The owner's bounds are a reference, not a measured tolerance.
        report.notes.append(f"[{other}] {player} {axis} outside owner range {offsets[index]:+.1f} at {at:+.3f}s")
    # A single bad frame can dwarf two seconds of standing on the saddle.
    high = owner["peak"]
    span = above_saddle(copy["frames"], copy["height"], high, pressed)
    if span:
        start, end, typical = span
        target = report.failures if not boarding and end - start >= 200_000 and typical > STEP_FLOOR else report.notes
        target.append(f"[{other}] {player} above owner peak for {(end-start)/1e6:.3f}s "
                      f"from {(start-pressed)/1e6:+.3f}s, median excess {typical:.1f}")


def above_saddle(frames, heights, high, pressed):
    """Longest continuous rise above the owner's path. A hidden frame breaks the interval."""
    longest, first = None, 0
    for i, (frame, height) in enumerate(zip(frames, heights)):
        index, at = frame
        if at < pressed or height <= high:
            first = i + 1
            continue
        if i and index != frames[i - 1][0] + 1:
            first = i
        if i > first and (longest is None or at - frames[first][1] > longest[0]):
            longest = at - frames[first][1], first, i
    if longest:
        _, first, last = longest
        return frames[first][1], frames[last][1], median(heights[first:last + 1]) - high


def stable_peak(track):
    """After a jump, compare against the last plausible height until the rider comes back down."""
    last = peak = track[0]["pelvis"][2]
    for a, b in pairwise(track):
        height = b["pelvis"][2]
        if height - last <= step_limit((b["t"] - a["t"]) / 1e6):
            last = height
            peak = max(peak, height)
    return peak


def check_visibility(report, label, track, pressed, end, *, boarding, owner, both_exit):
    # M7 has no stationary spectator. Each game can switch back to first person after standing.
    # Keep measuring the actor across that change. A culled pelvis can no longer show the landing.
    until = end if boarding and end else track[-1]["t"]
    hidden = [row for row in track if not drawn(row) and pressed <= row["t"] <= until]
    if not hidden:
        return
    offscreen = f"{label} off screen for {len(hidden)} samples, first at {(hidden[0]['t']-pressed)/1e6:+.3f}s"
    if owner:
        report.notes.append(offscreen)
        return
    if not (both_exit and end and track[-1].get("camera") == FIRST_PERSON and
            all(row["t"] > end and row.get("camera") in (RETURN_TO_PLAYER, FIRST_PERSON) for row in hidden)):
        report.missing.append(offscreen)
        return
    report.notes.append(f"{offscreen} after returning to first person")
    for a, b in pairwise(track):
        if b["t"] <= end or (drawn(a) and drawn(b)):
            continue
        if not a.get("position") or not b.get("position"):
            report.missing.append(f"{label} missing actor position after the camera change")
            return
        step = math.dist(a["position"], b["position"])
        limit = step_limit((b["t"] - a["t"]) / 1e6)
        if step > limit:
            report.failures.append(f"{label} actor step {step:.1f} at {(b['t']-pressed)/1e6:+.3f}s, limit {limit:.1f}")


def check_passenger_rise(report, label, track, pressed):
    """A passenger standing up on a stopped horse can look identical on both screens."""
    seat = next((row for row in reversed(track) if row["t"] < pressed and drawn(row)), None)
    if not seat:
        report.missing.append(f"{label} no visible passenger seat before E")
        return
    after = [row for row in track if row["t"] >= pressed]
    for row in after:
        if not drawn(row):
            report.missing.append(f"{label} passenger hidden near seat at {(row['t']-pressed)/1e6:+.3f}s")
            break
        if seat["pelvis"][2] - row["pelvis"][2] >= STEP_FLOOR:
            break
    peak = max((row for row in after if drawn(row)), key=lambda row: row["pelvis"][2], default=None)
    if not peak:
        return
    rise = max(0.0, peak["pelvis"][2] - seat["pelvis"][2])
    detail = f"{label} passenger rose {rise:.1f} above seat at {(peak['t']-pressed)/1e6:+.3f}s"
    if rise >= SEAT_RISE_LIMIT:
        report.failures.append(f"{detail}, expected <{SEAT_RISE_LIMIT:.1f}")
    else:
        report.notes.append(detail)


def check_passenger_landing(report, label, track, standing, owner):
    last = track[-1]
    if not drawn(last):
        report.missing.append(f"{label} final passenger pose hidden")
    elif not last.get("position_3d"):
        report.missing.append(f"{label} no root at landing")
    else:
        height = last["pelvis"][2] - last["position_3d"][2]
        if height < MIN_STANDING_HEIGHT:
            report.failures.append(f"{label} pelvis still at seat height, {height:.1f} above root")
    if not owner or not standing:
        return
    after = [row for row in track if row["t"] >= standing]
    if any(row.get("camera") is None for row in after):
        report.missing.append(f"{label} camera samples missing after standing")
        return
    restored = next((r["t"] for r in after if r["camera"] == FIRST_PERSON), None)
    if restored is None and last["t"] - standing < 1_000_000:
        report.missing.append(f"{label} camera return unobserved")
    elif restored is None or restored - standing > 1_000_000:
        report.failures.append(f"{label} camera did not return to first person within 1s")
    elif any(r["camera"] != FIRST_PERSON for r in after if r["t"] > restored):
        report.failures.append(f"{label} camera left first person again after standing")
    else:
        report.notes.append(f"{label} camera returned {(restored-standing)/1e6:.3f}s after standing")


def rider_track(report, screen, player, before, frames, pressed, *, end=None, boarding=None, mark=None, lift=None,
                both_exit=False):
    label = f"[{screen}] {player}"
    rider = before["riders"][PLAYERS[player]]
    track = [row for row in frames if row["id"] == rider["form"]]
    if not track or not track[0]["t"] < pressed < track[-1]["t"]:
        report.missing.append(f"{label} body samples must cover both sides of E")
        return None
    if any(not row.get("subject") or row.get("world") != before["world"] or row.get("actor_life") != rider["life"]
           or row.get("owner") != int(PLAYERS[player]) for row in track):
        report.missing.append(f"{label} body identity does not match the seat")
        return None
    if len({(row["subject"], row.get("registration")) for row in track}) != 1:
        report.failures.append(f"{label} body replaced during {'boarding' if boarding else 'exit'}")
        return None
    if (any(not row.get("pelvis") or "flags_3d" not in row for row in track)
            or any(a["t"] >= b["t"] for a, b in pairwise(track))
            or {row["t"] for row in track} != {row["t"] for row in frames}):
        report.missing.append(f"{label} incomplete pelvis track")
        return None
    check_visibility(report, label, track, pressed, end, boarding=boarding, owner=screen == player, both_exit=both_exit)
    check_steps(report, label, track, pressed, passenger_boarding=boarding == "passenger", mark=mark,
                seat=(end, lift) if end and lift and screen == player else None)
    if not boarding and rider["handle"] != before["horse"]["driver"]:
        check_passenger_rise(report, label, track, pressed)
        check_passenger_landing(report, label, track, end, screen == player)
    last = track[-1]
    visible = [(i, row["t"]) for i, row in enumerate(track) if drawn(row)]
    track = [row for row in track if drawn(row)]
    if not track:
        return None
    roots = [(math.dist(row["position"], row["position_3d"]), row["t"]) for row in track
             if "position" in row and "position_3d" in row]
    if roots:
        distance, at = max(roots)
        report.notes.append(f"{label} largest root to actor gap {distance:.1f} at {(at-pressed)/1e6:+.3f}s")
    x, y, z = before["horse"]["position"]
    return {"frames": visible,
            "last": last.get("position"), "hidden_landing": both_exit and not drawn(last),
            "peak": stable_peak(track) - z,
            "height": [row["pelvis"][2] - z for row in track],
            "distance": [math.dist(row["pelvis"][:2], (x, y)) for row in track]}


def check_clips(report, label, entries, pressed, *, boarding=None, driver=False):
    poses = [row for row in entries if row["kind"] == "pos"]
    start, finish = ((0, "standing"), (3, "seated")) if boarding else ((3, "seated"), (0, "standing"))
    if not any(row["sit"] == start[0] and row["t"] < pressed for row in poses):
        report.missing.append(f"{label} no {start[1]} graph sample before E")
    if any(b["f"] != a["f"] + 1 for a, b in pairwise(poses)):
        report.missing.append(f"{label} gap in graph frames")
    end = next((p["t"] for p in poses if p["t"] > pressed and p["sit"] == finish[0]), None)
    if not end:
        report.missing.append(f"{label} no {finish[1]} graph sample after E")
    else:
        report.notes.append(f"{label} first {finish[1]} at {(end - pressed) / 1e6:+.3f}s")
    clips = [row for row in entries if row["kind"] == "clips"]
    if not clips:
        report.missing.append(f"{label} no clip observations")
    report.failures.extend(bad_clip_spans(label, clips))
    played = {name for row in clips if row["t"] >= pressed for name in row["clips"]}
    if boarding:
        climbs = {"HorseEnter", "pa_HorseEnter"}
        if boarding == "passenger":
            accepted = {row["event"] for row in entries if row["kind"] in ("graph", "input")
                        and row["t"] >= pressed and row.get("taken", True)}
            if (accepted | played) & climbs:
                report.failures.append(f"{label} passenger started the driver's climbing animation")
        elif not played & climbs:
            report.missing.append(f"{label} driver climb not observed")
        report.notes.append(f"{label} entry clips: {', '.join(sorted(played)) or 'none observed'}")
    else:
        exits = sorted(name for name in played if "exit" in name.lower() or "dismount" in name.lower())
        if driver and not played & {"HorseExit", "pa_HorseExit"}:
            report.missing.append(f"{label} driver exit clip not observed")
        report.notes.append(f"{label} exit clip names: {', '.join(exits) or 'none observed'}")
    return end


def capsule_solid(row):
    # bhkCharacterController's capsule layer and no-collision bit. A missing filter proves neither.
    value = (row.get("controller") or {}).get("filter")
    if isinstance(value, int) and value & 0x7F == 30:
        return not value & 0x8000
    return None


def check_passenger_capsule(report, label, entries, horse_frames, pressed):
    """A passenger can change filter for one update while leaving, on either side of the sit change."""
    seat = previous = None
    for row in entries:
        if row["kind"] != "pos":
            continue
        if row["sit"] == 3:
            seat = row.get("pos")
        if row["t"] < pressed:
            continue
        if not seat or not row.get("pos"):
            report.missing.append(f"{label} no seat position for the capsule check")
            return
        if math.dist(row["pos"], seat) >= STEP_FLOOR:
            return

        solid = capsule_solid(row)
        if solid is None:
            report.missing.append(f"{label} capsule filter unavailable over the saddle")
            continue
        if not solid:
            continue
        mount = capsule_solid(horse_frames.get(row["f"], {}))
        if mount is None:
            report.missing.append(f"{label} horse capsule filter unavailable over the saddle")
        elif not mount:
            report.notes.append(f"{label} horse collision off at {(row['t']-pressed)/1e6:+.3f}s")
        elif previous and previous["f"] + 1 == row["f"]:
            report.failures.append(f"{label} copy collides over the saddle from {(previous['t']-pressed)/1e6:+.3f}s")
            return
        else:
            previous = row
            report.notes.append(f"{label} both capsules solid over the saddle at {(row['t']-pressed)/1e6:+.3f}s")


def note_passenger_release(report, screen, rider, horse_frames, pressed):
    """The first controller step can lift a rider before the graph starts to fall."""
    poses = {row["f"]: row for row in rider if row["kind"] == "pos"}
    off = next((row for row in poses.values() if row["t"] >= pressed and row["sit"] == 0), None)
    if not off:
        report.notes.append(f"[{screen}] passenger release frame unavailable")
        return
    frame = off["f"]
    first = off.get("controller") or {}
    second = poses.get(frame + 1, {}).get("controller") or {}
    if "flags" not in first or any(len(c.get("step") or ()) < 3 for c in (first, second)):
        report.notes.append(f"[{screen}] passenger release details unavailable")
        return
    names = {True: "on", False: "off", None: "unknown"}
    before, after = (names[capsule_solid(horse_frames.get(i, {}))] for i in (frame - 1, frame))
    flag = "set" if first["flags"] & 0x200 else "clear"
    report.notes.append(f"[{screen}] passenger release at {(off['t']-pressed)/1e6:+.3f}s, "
                        f"horse collision {before} -> {after}, flag 0x200 {flag}, "
                        f"vertical speed {first['step'][2]:+.1f} -> {second['step'][2]:+.1f}")


def check_passenger_exit(report, screen, player, horse, events, rider, pressed, *, standing=None):
    """Neither player steers while the passenger drops beside the horse, even when both get off."""
    # With two departures the horse plays the driver's exit before the passenger falls.
    start = standing or pressed
    horse_frames = {row["f"]: row for row in events if row.get("actor") == horse["form"] and row["kind"] == "pos"}
    if screen == player:
        note_passenger_release(report, screen, rider, horse_frames, pressed)
    else:
        check_passenger_capsule(report, f"[{screen}] {player}", rider, horse_frames, pressed)
    frames = {row["f"] for row in rider if row["kind"] == "pos" and row["t"] >= start}
    poses = [row for row in horse_frames.values() if row["t"] >= start and row.get("pos")]
    if not poses or not frames.issubset(row["f"] for row in poses):
        report.missing.append(f"[{screen}] horse position missing during passenger exit")
    if poses:
        # The section's view is read before the press, and the horse can still settle after it (bank M3).
        origin = poses[0]["pos"] if standing else horse["position"]
        if not standing:
            settled = (row for row in horse_frames.values() if row["t"] <= pressed and row.get("pos"))
            if last := max(settled, key=lambda row: row["t"], default=None):
                origin = last["pos"]
        for axes, name, limit in ((2, "sideways", MAX_SIDEWAYS), (3, "in 3D", 10)):
            distance, at = max((math.dist(row["pos"][:axes], origin[:axes]), row["t"]) for row in poses)
            message = f"[{screen}] horse moved {distance:.1f} units {name} during passenger exit at {(at-pressed)/1e6:+.3f}s"
            if distance >= limit:
                report.failures.append(f"{message}, expected <{limit}")
            else:
                report.notes.append(message)


def rider_motion(before, riders, bodies, events, pressed, *, boarding=None):
    report = RideReport()
    both_exit = not boarding and len(riders) == 2
    for player in riders:
        tracks = {}
        mark = lift = None
        if boarding == "driver":
            form = before[player]["riders"][PLAYERS[player]]["form"]
            mark = climb_mark(bodies[player], events[player], form, pressed)
            lift = seat_lift(events[player], before[player]["horse"]["form"], pressed)
        for screen in PLAYERS:
            rider = before[screen]["riders"][PLAYERS[player]]
            driver = rider["handle"] == before[screen]["horse"]["driver"]
            entries = [e for e in events[screen] if e.get("actor") == rider["form"]]
            end = check_clips(report, f"[{screen}] {player}", entries, pressed, boarding=boarding, driver=driver)
            if not boarding and not driver:
                check_passenger_exit(report, screen, player, before[screen]["horse"], events[screen], entries,
                                     pressed, standing=end if both_exit else None)
            tracks[screen] = rider_track(report, screen, player, before[screen], bodies[screen], pressed, end=end,
                                         boarding=boarding, mark=mark, lift=lift, both_exit=both_exit)
        if boarding != "passenger" and all(tracks.values()):
            compare_paths(report, player, tracks, pressed, boarding=boarding)
    return report
