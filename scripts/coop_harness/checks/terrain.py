"""Compare both views of a horse on the Riverwood riverbank."""
from bisect import bisect_left, bisect_right
from itertools import pairwise

from .riders import RideReport, STEP_FLOOR, drawn, step_limit

STOP_SECONDS = 0.3
STOP_DISTANCE = 2
SHOWN_LATE_US = 500_000  # the drawn horse trails its driver by 0.15 to 0.35 s, the most on a busy machine
HEIGHT_APART = 40  # units off its driver's path: on a bank this steep a copy that far to the side stands so
FIRST_FRAME_US = 100_000  # the copy's track may begin up to one recorded frame gap before its driver's


def height_steps(rows):
    """When each climb or drop ended, how far it went and where. A climb can be spread over consecutive frames. Never
    fold a reversal into it."""
    jumps = []
    for first, last in pairwise(rows):
        dz = last["position_3d"][2] - first["position_3d"][2]
        if abs(dz) <= step_limit((last["t"] - first["t"]) / 1e6):
            continue
        if jumps and jumps[-1][0] == first["t"] and jumps[-1][1] * dz > 0:
            dz += jumps.pop()[1]
        jumps.append((last["t"], dz, last["position_3d"][2]))
    return jumps


def check_climb(report, driver, other, tracks):
    # The height range alone cannot see an extra bounce during the driver's climb. The copy may still be on its way
    # down from the last climb, so compare where they end.
    climbs = height_steps(tracks[driver])
    for at, dz, top in height_steps(tracks[other]):
        match = next((n for n, (when, rise, end) in enumerate(climbs)
                      if 0 <= at - when <= SHOWN_LATE_US and rise * dz > 0 and abs(end - top) <= STEP_FLOOR), None)
        if match is None:
            elapsed = (at - tracks[other][0]["t"]) / 1e6
            report.failures.append(f"[{other}] extra horse height step {dz:+.1f} at +{elapsed:.3f}s")
        else:
            del climbs[:match + 1]


def check_heights(report, other, owner, copy):
    """Judge the ride and the stop together. Both horses can bob out of phase on a slope."""
    times = [row["t"] for row in owner]
    for key in ("position", "position_3d"):
        heights = [row[key][2] for row in owner]
        peak = 0
        at = copy[0]["t"]
        for row in copy:
            start = row["t"] - SHOWN_LATE_US
            low = bisect_left(times, start)
            high = bisect_right(times, row["t"])
            # The recorders start a frame apart. Compare the opening pose with the driver's first pose.
            if times[0] - FIRST_FRAME_US <= row["t"] < times[0]:
                high = 1
            if low == high:
                report.missing.append(f"[{other}] horse sample without a driver observation")
                return
            nearby = heights[low:high]
            # Include the part of an ordinary slope inside the window. A jump has no intermediate poses.
            if low and start < times[low]:
                dt = times[low] - times[low - 1]
                dz = heights[low] - heights[low - 1]
                if abs(dz) <= step_limit(dt / 1e6):
                    nearby.append(heights[low] - dz * (times[low] - start) / dt)
            z = row[key][2]
            outside = max(z - max(nearby), min(nearby) - z)
            if outside > peak:
                peak, at = outside, row["t"]
        elapsed = (at - copy[0]["t"]) / 1e6
        note = f"[{other}] horse {key} height {peak:.1f} outside driver range at +{elapsed:.3f}s"
        if peak >= HEIGHT_APART:
            report.failures.append(f"{note}, expected <{HEIGHT_APART}")
        else:
            report.notes.append(note)


def bank_motion(driver, subject, before, tracks):
    report = RideReport()
    other = "guest" if driver == "host" else "host"
    for who in (driver, other):
        horse = before[who]["horse"]
        rows = tracks[who]
        if not rows or rows[-1]["t"] - rows[0]["t"] < STOP_SECONDS * 1e6 or any(
                not 0 < b["t"] - a["t"] <= 100_000 for a, b in pairwise(rows)):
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
        check_heights(report, other, tracks[driver], tracks[other])
    return report
