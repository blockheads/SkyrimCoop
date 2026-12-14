"""Compare both views of a horse on the Riverwood riverbank."""
from itertools import pairwise
import math

from .riders import RideReport, STEP_FLOOR, drawn, step_limit

STOP_SECONDS = 0.3
STOP_DISTANCE = 2


def height_steps(rows):
    for first, last in pairwise(rows):
        dz = last["position_3d"][2] - first["position_3d"][2]
        if abs(dz) > step_limit((last["t"] - first["t"]) / 1e6):
            yield last["t"], dz


def check_climb(report, driver, other, tracks):
    # The driver's own horse can climb the rock in one frame. The copy may spread
    # that out. It cannot play an extra climb or a bounce back down.
    climbs = list(height_steps(tracks[driver]))
    for at, dz in height_steps(tracks[other]):
        match = next((n for n, (when, rise) in enumerate(climbs)
                      if abs(when - at) <= 300_000 and abs(rise - dz) <= STEP_FLOOR), None)
        if match is None:
            elapsed = (at - tracks[other][0]["t"]) / 1e6
            report.failures.append(f"[{other}] extra horse height step {dz:+.1f} at +{elapsed:.3f}s")
        else:
            del climbs[:match + 1]


def check_bank_stop(report, driver, other, tracks):
    # Compare the same final window. Two controllers bobbing out of phase on
    # a slope need not agree frame for frame on the height of the floor.
    end = min(rows[-1]["t"] for rows in tracks.values())
    start = end - STOP_SECONDS * 1e6
    stopped = {who: [r for r in rows if start <= r["t"] <= end] for who, rows in tracks.items()}
    for who, rows in stopped.items():
        if len(rows) < 2 or tracks[who][0]["t"] > start:
            report.missing.append(f"[{who}] no shared {STOP_SECONDS}s stop window")
            return
        if any(math.dist(r["position"][:2], rows[0]["position"][:2]) >= STOP_DISTANCE for r in rows):
            report.missing.append(f"[{who}] horse still moving horizontally in the stop window")
            return
    for key, limit in (("position", 10), ("position_3d", 12)):
        heights = [row[key][2] for row in stopped[driver]]
        low, high = min(heights), max(heights)
        copy = [row[key][2] for row in stopped[other]]
        excess = max(0, max(copy) - high, low - min(copy))
        report.notes.append(f"[{driver}] stopped {key} Z {low:.1f} to {high:.1f}, [{other}] {excess:.1f} outside")
        if excess >= limit:
            report.failures.append(f"[{other}] horse {key} height {excess:.1f} outside driver range, expected <{limit}")
        if key == "position" and high - low >= STOP_DISTANCE:
            report.missing.append(f"[{driver}] horse did not come to rest on the bank (height varied {high-low:.1f})")


def bank_motion(driver, subject, before, tracks):
    report = RideReport()
    other = "guest" if driver == "host" else "host"
    for who in (driver, other):
        horse = before[who]["horse"]
        rows = tracks[who]
        if len(rows) < 2 or any(not 0 < b["t"] - a["t"] <= 100_000 for a, b in pairwise(rows)):
            report.missing.append(f"[{who}] missing, gapped or unordered horse track")
        elif (any(r["id"] != horse["form"] or r.get("actor_life") != horse["life"]
                  or r.get("world") != before[who]["world"] or r.get("subject") != subject for r in rows)
              or len({r.get("registration") for r in rows}) != 1
              or (who == "guest" and not rows[0].get("registration"))):
            report.missing.append(f"[{who}] horse identity does not match the ride")
        elif any(not r.get("position") or not r.get("position_3d") or "flags_3d" not in r or not drawn(r) for r in rows):
            report.missing.append(f"[{who}] incomplete drawn horse track")
    if not report.missing:
        check_climb(report, driver, other, tracks)
        check_bank_stop(report, driver, other, tracks)
    return report
