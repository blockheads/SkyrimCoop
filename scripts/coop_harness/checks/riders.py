"""Evaluate boarding and dismounts from captured frames, independently on the two games."""
import math
from dataclasses import dataclass, field
from itertools import pairwise
from statistics import median

from .mounts import PLAYERS


@dataclass
class RideReport:
    failures: list[str] = field(default_factory=list)
    missing: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)


def step_limit(seconds, most=40.0):
    """The existing riders_smooth limit. The instant boarding exception never applies on exit."""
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


def drawn(row):
    # BodyTrace samples this root and the pelvis together. The actor's frustum bit can be stale.
    return not row["flags_3d"] & (1 << 20)  # NiAVObject::kNotVisible


def check_steps(report, label, frames, pressed, *, passenger_boarding=False):
    """Keep each jump in order. On a clean track show the step closest to its limit."""
    worst, snaps = None, []
    for previous, current in pairwise(frames):
        seconds = (current["t"] - previous["t"]) / 1e6
        moved = math.dist(previous["pelvis"], current["pelvis"])
        limit = step_limit(seconds)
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
            if (passenger_boarding and moved <= 220 and current["t"] >= pressed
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


def compare_paths(report, player, tracks, pressed):
    other = "guest" if player == "host" else "host"
    owner, copy = tracks[player], tracks[other]
    for axis in ("height", "distance"):
        offsets = range_excess(owner[axis], copy[axis])
        index = max(range(len(offsets)), key=lambda i: abs(offsets[i]))
        at = (copy["frames"][index][1] - pressed) / 1e6
        # The owner's bounds are a reference, not a measured tolerance.
        report.notes.append(f"[{other}] {player} {axis} outside owner range {offsets[index]:+.1f} at {at:+.3f}s")
    # A single bad frame can dwarf two seconds of standing on the saddle.
    high = max(owner["height"])
    span = above_saddle(copy["frames"], copy["height"], high, pressed)
    if span:
        start, end, typical = span
        report.notes.append(f"[{other}] {player} above owner peak for {(end-start)/1e6:.3f}s "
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


def rider_track(report, screen, player, before, frames, pressed, *, end=None, passenger_boarding=False):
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
        report.failures.append(f"{label} body replaced during exit")
        return None
    if (any(not row.get("pelvis") or "flags_3d" not in row for row in track)
            or any(a["t"] >= b["t"] for a, b in pairwise(track))
            or {row["t"] for row in track} != {row["t"] for row in frames}):
        report.missing.append(f"{label} incomplete pelvis track")
        return None
    hidden = [row["t"] for row in track if not drawn(row) and pressed <= row["t"] <= (end or track[-1]["t"])]
    if hidden:
        target = report.notes if screen == player else report.missing
        target.append(f"{label} off screen for {len(hidden)} samples, first at {(hidden[0]-pressed)/1e6:+.3f}s")
    check_steps(report, label, track, pressed, passenger_boarding=passenger_boarding)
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
            "height": [row["pelvis"][2] - z for row in track],
            "distance": [math.dist(row["pelvis"][:2], (x, y)) for row in track]}


def check_clips(report, label, entries, pressed, *, boarding=None):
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
        report.notes.append(f"{label} exit clip names: {', '.join(exits) or 'none observed'}")
    return end


def rider_motion(before, riders, bodies, events, pressed, *, boarding=None):
    report = RideReport()
    for player in riders:
        tracks = {}
        for screen in PLAYERS:
            form = before[screen]["riders"][PLAYERS[player]]["form"]
            entries = [e for e in events[screen] if e.get("actor") == form]
            end = check_clips(report, f"[{screen}] {player}", entries, pressed, boarding=boarding)
            tracks[screen] = rider_track(report, screen, player, before[screen], bodies[screen], pressed, end=end,
                                         passenger_boarding=boarding == "passenger")
        if not boarding and all(tracks.values()):
            compare_paths(report, player, tracks, pressed)
    return report
