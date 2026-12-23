"""Movement traces of a player and its copy."""
import math

from . import Missing, findings
from .inventory import number, point
from .session import differences, field

# Measured by input in QASmoke, Riverwood and on the plains (repro-mcp.md, Phase 3).
RUN_SPEED = 350.0  # units/s, sprint 490-500
# A strafing copy's frame off its owner's speed. It closes a gap at up to a third over the pace.
STUTTER = 0.35
STEADY = 0.1  # seconds
EVEN_FRAME, EVEN_GAP = 0.025, 0.030  # an engine frame's length, and the time between two
OWNER_STOP = 0.050


def position_frames(entries, game, who):
    for e in entries:
        if e.get("kind") == "pos" and e.get("game") == game and e.get("who") == who:
            field(e, "time", int, float)
            point(e.get("pos"), f"{who} position")
            yield e


def strafe_path(entries, game, who, yaw=None):
    """[(time, lateral)]: that actor's position along the strafer's right axis (its yaw at the start), per frame."""
    points = list(position_frames(entries, game, who))
    if not points:
        return [], yaw
    yaw = field(points[0], "yaw", int, float) if yaw is None else yaw
    right = (math.cos(yaw), -math.sin(yaw))
    return [(e["time"], e["pos"][0] * right[0] + e["pos"][1] * right[1]) for e in points], yaw


def lateral_at(path, t):
    """The path's lateral position at time t, linear between frames."""
    for (t0, x0), (t1, x1) in zip(path, path[1:]):
        if t0 <= t <= t1:
            return x0 + (x1 - x0) * (t - t0) / (t1 - t0) if t1 > t0 else x0
    return None


def compare_strafe(owner, copy):
    """How the copy's path follows the owner's: its delay (s), and after it the mean and worst error (units)."""
    def errors(delay):
        found = [(t, x, lateral_at(owner, t - delay)) for t, x in copy]
        return [(t, x, o) for t, x, o in found if o is not None]
    if not owner or not copy:
        return None
    # A delay with no overlap cannot win by having zero error.
    best, mean, found = None, math.inf, []
    for hundredths in range(80):
        delay = hundredths / 100
        if aligned := errors(delay):
            error = sum(abs(x - o) for _, x, o in aligned) / len(aligned)
            if error < mean:
                best, mean, found = delay, error, aligned
    if not found:
        return None
    worst = max(found, key=lambda f: abs(f[1] - f[2]))
    return {"delay": best, "mean": round(mean, 1), "worst": round(abs(worst[1] - worst[2]), 1), "frames": len(found)}


def frame_lengths(entries, game, who):
    """{time: seconds}: that actor's frames' engine lengths (the trace's dt), where recorded."""
    return {e["time"]: number(e["dt"], "frame duration") / 1000 for e in entries
            if e["kind"] == "pos" and e["game"] == game and e["who"] == who and e.get("dt")}


def frame_speeds(path, lengths=None):
    """[(time, speed)] between a path's frames: each frame's move over the engine frame that made it (the earlier
    one's length: smoothness.frame_speeds), or at 60 frames a second without lengths (the harness's own stamps jitter
    by up to a frame, so a game dropping to 40 fps read as a copy running fast)."""
    lengths = lengths or {}
    return [((t0 + t1) / 2, (x1 - x0) / lengths.get(t0, 1 / 60)) for (t0, x0), (t1, x1) in zip(path, path[1:]) if t1 > t0]


def strafe_stutters(owner, copy, delay, owner_lengths, copy_lengths):
    """The copy's frames that move over STUTTER faster or slower than its owner did then, two or more in a row, and how
    many frames were judged: ([(time, owner's speed, copy's speed)], judged). A judged frame has its owner moving
    steadily for STEADY seconds either side (a turn blends over a snapshot interval), and ran evenly itself, as did its
    neighbours. A copy has nothing to play while its owner's game stops for over OWNER_STOP."""
    theirs, found, streak, judged = frame_speeds(owner, owner_lengths), [], [], 0
    lengths = [copy_lengths.get(t, 1 / 60) for t, _ in copy]
    uneven = [dt > EVEN_FRAME or t1 - t0 > EVEN_GAP for (t0, _), (t1, _), dt in zip(copy, copy[1:], lengths) if t1 > t0]
    stops = [t1 for (t0, _), (t1, _) in zip(owner, owner[1:]) if t1 - t0 > OWNER_STOP]
    for i, (time, speed) in enumerate(frame_speeds(copy, copy_lengths)):
        at = time - delay
        near = [v for t, v in theirs if abs(t - at) <= STEADY]
        typical = sorted(near)[len(near) // 2] if near else 0
        steady = len(near) >= 5 and abs(typical) >= 200 and max(near) - min(near) <= 0.15 * abs(typical)
        if not steady or any(uneven[max(0, i - 1):i + 2]) or any(abs(stop - at) <= STEADY for stop in stops):
            streak = []
            continue
        judged += 1
        if abs(speed - typical) <= STUTTER * abs(typical):
            streak = []
            continue
        streak.append((round(time, 3), round(typical), round(speed)))
        found += streak if len(streak) == 2 else streak[-1:] if len(streak) > 2 else []
    return found, judged


def animation_lags(entries, game, who, yaw):
    """For each strafe turn of that actor: ms from its movement turning to its graph's Direction flipping."""
    right = (math.cos(yaw), -math.sin(yaw))
    lateral = lambda e: e["pos"][0] * right[0] + e["pos"][1] * right[1]
    frames = [e for e in entries if e["kind"] == "pos" and e["game"] == game and e["who"] == who and "Direction" in (e.get("floats") or {})]
    lags = []
    for before, after in zip(frames, frames[1:]):
        if {before["floats"]["Direction"], after["floats"]["Direction"]} != {0.25, 0.75}:
            continue
        near = [e for e in frames if abs(e["time"] - after["time"]) < 0.15]
        moves = [(b["time"], lateral(b) - lateral(a)) for a, b in zip(near, near[1:])]
        settled = [m for t, m in moves if t > after["time"] + 0.08]
        if not settled:
            continue
        way = 1 if sum(settled) > 0 else -1
        turned = next((t for t, m in moves if m * way > 1.0), None)
        if turned is not None:
            lags.append(round((after["time"] - turned) * 1000))
    return lags


def height_path(entries, game, who):
    """[(time, z)]: that actor's height per frame."""
    return [(e["time"], e["pos"][2]) for e in position_frames(entries, game, who)]


def jump_reversals(path, rest, lift=8.0, still=0.3):
    """The frames an airborne path (over `rest` + `lift`) turns back the way it came: a vanilla jump rises, then falls,
    turning once; a stutter turns more. (time, z)."""
    turns, way = [], 0
    for (t0, z0), (t1, z1) in zip(path, path[1:]):
        if min(z0, z1) < rest + lift:
            way = 0  # landed: the next jump starts afresh
            continue
        if abs(z1 - z0) < still:
            continue
        now = 1 if z1 > z0 else -1
        if way and now != way:
            turns.append((round(t1, 3), round(z1, 1)))
        way = now
    return turns


def strafe_summary(entries, owner, copy, watcher, strafer, yaw, result):
    if not result:
        return dict(tracking=None)
    lags = animation_lags(entries, watcher, "copy", yaw)
    stutters, judged = strafe_stutters(owner, copy, result["delay"],
                                      owner_lengths=frame_lengths(entries, strafer, "owner"),
                                      copy_lengths=frame_lengths(entries, watcher, "copy"))
    return dict(tracking=result, lags=lags, judged=judged, stutters=stutters)


def strafe(row):
    if not row.get("tracking"):
        raise Missing("no overlapping frames between the owner and copy")
    lags = field(row, "lags", list)
    problems, gaps = [], []
    if not lags:
        gaps.append("no measurable Direction flips at strafe turns")
    elif not (-35 <= sum(lags) / len(lags) <= 16 and -80 <= min(lags) and max(lags) <= 34):
        problems.append(f"animation flips {sorted(lags)} ms after movement turns, limits -35 to 16 mean and -80 to 34 each")
    if field(row, "judged", int) < 30:
        gaps.append(f"only {row['judged']} steady frames, need 30")
    if field(row, "stutters", list):
        problems.append(f"{len(row['stutters'])} frames in a row over 35% off: (time, owner, copy) {row['stutters']}")
    return findings(problems, gaps)


COURSE = ("walk", "run", "sprint", "strafe", "curve")


def poses(row):
    """Every leg has to move its owner before the copy's pose says anything."""
    legs, pose = field(row, "legs", dict), field(row, "copy", dict)
    frames = field(pose, "frames", int)
    held = field(pose, "held", float, int)
    gaps = [f"owner never moved in {name}" for name in COURSE if not legs.get(name)]
    if legs.get("run") and legs.get("sprint"):
        run, sprint = (field(legs[name], "speed", int, float) for name in ("run", "sprint"))
        # Scenery can slow the measured run enough for another ordinary run to beat it.
        reference = max(RUN_SPEED, run)
        if sprint < 1.1 * reference:
            gaps.append(f"sprint at {sprint} units/s needs 10% over {reference:g} (measured run {run})")
    if frames < 200:
        gaps.append(f"only {frames} drawn moving frames, need 200")
    problems = []
    if held > 0.015:
        problems.append(f"copy's feet held for {held:.1%} of moving frames, limit 1.5%")
    return findings(problems, gaps)


def jump_progress(path, rest, after):
    heights = [number(z, "height") - rest for t, z in path if t >= after]
    up = next((i for i, z in enumerate(heights) if z > 20), None)
    return dict(frames=len(heights), peak=max(heights, default=None),
                landed=up is not None and any(z < 3 for z in heights[up:]))


def landed(row, ground=None):
    if not field(row, "frames", int):
        raise Missing("no position frames since the jump press")
    problems = []
    if field(row, "peak", int, float) <= 20:
        problems.append(f"rose only {row['peak']:.1f} units")
    elif not field(row, "landed", bool):
        problems.append("did not land below 3 units after the rise")
    if ground is not None:
        problems += differences(row, dict(character_state=ground, in_jump=False))
    return problems


def jump_summary(owner, copy, rest, result):
    def path_stats(path):
        if not path:
            raise Missing("empty jump path")
        step = max((abs(b - a) for (_, a), (_, b) in zip(path, path[1:])), default=0)
        return dict(peak=max(z for _, z in path) - rest,
                    step=step, turns=jump_reversals(path, rest))

    return dict(owner=path_stats(owner), copy=path_stats(copy), tracking=result)


def jumps(row):
    owner, copy = row["owner"], row["copy"]
    result = row.get("tracking")
    gaps, problems = [], []
    if not result:
        gaps.append("no overlapping jump frames")
    if owner["peak"] < 20 or len(owner["turns"]) != 3:
        gaps.append(f"expected three owner jumps, saw {owner}")
    if copy["step"] > 2 * owner["step"] + 2:
        problems.append(f"copy hops {copy['step']:.1f} in a frame, owner {owner['step']:.1f} at most")
    if len(copy["turns"]) > len(owner["turns"]):
        problems.append(f"extra mid-air turns: copy {copy['turns'][:6]}, owner {owner['turns']}")
    if abs(copy["peak"] - owner["peak"]) > 10:
        problems.append(f"copy peak {copy['peak']:.1f}, owner {owner['peak']:.1f}")
    if result and result["worst"] > 35:
        problems.append(f"worst tracking error {result['worst']} exceeds 35")
    return findings(problems, gaps)
