"""Evaluate a dismount from captured frames, independently on the two games."""
import math
from dataclasses import dataclass, field
from itertools import pairwise

from .mounts import PLAYERS


@dataclass
class ExitReport:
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


def check_steps(report, label, frames, pressed):
    """Keep each jump in order. On a clean track show the step closest to its limit."""
    worst = None
    for previous, current in pairwise(frames):
        seconds = (current["t"] - previous["t"]) / 1e6
        moved = math.dist(previous["pelvis"], current["pelvis"])
        limit = step_limit(seconds)
        at = (current["t"] - pressed) / 1e6
        dz = current["pelvis"][2] - previous["pelvis"][2]
        detail = (f"{label} pelvis step {moved:.1f} (height {dz:+.1f}) in "
                  f"{seconds * 1000:.1f} ms at {at:+.3f}s, limit {limit:.1f}")
        if moved > limit:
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
    for axis in ("height", "distance"):
        owner, copy = tracks[player], tracks[other]
        offsets = range_excess(owner[axis], copy[axis])
        index = max(range(len(offsets)), key=lambda i: abs(offsets[i]))
        at = (copy["time"][index] - pressed) / 1e6
        # The owner's bounds are a reference, not a measured tolerance.
        report.notes.append(f"[{other}] {player} {axis} outside owner range {offsets[index]:+.1f} at {at:+.3f}s")


def rider_track(report, screen, player, before, frames, pressed):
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
    if (any(not row.get("pelvis") for row in track)
            or any(a["t"] >= b["t"] for a, b in pairwise(track))
            or {row["t"] for row in track} != {row["t"] for row in frames}):
        report.missing.append(f"{label} incomplete pelvis track")
        return None
    check_steps(report, label, track, pressed)
    x, y, z = before["horse"]["position"]
    return {"time": [row["t"] for row in track],
            "height": [row["pelvis"][2] - z for row in track],
            "distance": [math.dist(row["pelvis"][:2], (x, y)) for row in track]}


def check_clips(report, label, entries, pressed):
    poses = [row for row in entries if row["kind"] == "pos"]
    if not any(row["sit"] == 3 and row["t"] < pressed for row in poses):
        report.missing.append(f"{label} no seated graph sample before E")
    if any(b["f"] != a["f"] + 1 for a, b in pairwise(poses)):
        report.missing.append(f"{label} gap in graph frames")
    standing = next((p for p in poses if p["t"] > pressed and p["sit"] == 0), None)
    if not standing:
        report.missing.append(f"{label} no standing graph sample after E")
    else:
        report.notes.append(f"{label} first standing at {(standing['t'] - pressed) / 1e6:+.3f}s")
    clips = [row for row in entries if row["kind"] == "clips"]
    if not clips:
        report.missing.append(f"{label} no clip observations")
    report.failures.extend(bad_clip_spans(label, clips))
    exits = sorted({name for row in clips if row["t"] >= pressed for name in row["clips"]
                    if "exit" in name.lower() or "dismount" in name.lower()})
    report.notes.append(f"{label} exit clip names: {', '.join(exits) or 'none observed'}")


def exit_motion(before, departing, bodies, events, pressed):
    report = ExitReport()
    for player in departing:
        tracks = {}
        for screen in PLAYERS:
            form = before[screen]["riders"][PLAYERS[player]]["form"]
            entries = [e for e in events[screen] if e.get("actor") == form]
            check_clips(report, f"[{screen}] {player}", entries, pressed)
            tracks[screen] = rider_track(report, screen, player, before[screen], bodies[screen], pressed)
        if all(tracks.values()):
            compare_paths(report, player, tracks, pressed)
    return report
