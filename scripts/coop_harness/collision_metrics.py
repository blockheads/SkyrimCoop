"""How a physics object moved, as numbers a vanilla game sets the range for (docs/requirements/general/
own-game-first.md, R3). Pure: a body trace's samples in, metrics out; no games.

A path is [(seconds, position, speed)] of one reference in one game, in order: its 3D each frame and its body's speed.
"""
import math
import statistics

from .common import LOOSE_APART

MOVE = 0.05       # units a frame: smaller steps are rest
REST_PATH = 0.5   # units around where it came to rest that an object may tremble
QUIET = 0.3       # seconds of observed rest
STEP = 2 / 60     # Havok steps 1/60 s, sometimes twice in a frame: a frame's move is at most its speed over this
TURN = -0.5       # cosine between two frames' moves: below it the second turns back on the first
SHAKE_MOVE = 0.5  # visible reversal on both legs
MAX_SHAKE = 12    # visible reversals in any one second: fewer is over before anyone looks
# How far past vanilla's own rounds an object may go: half as far again, at least this much. Nobody sees less.
SHARE = 0.5
FLOORS = {"moved": 20.0, "path": 20.0, "seconds": 1.0, "peak": 50.0, "fell": 20.0}


def path_of(entries, ref):
    """The path of `ref` from a body trace's entries (harness body_trace)."""
    path = []
    for entry in entries:
        if entry.get("id") != ref or entry.get("rendered"):
            continue
        body = (entry.get("bodies") or [{}])[0]
        path.append((entry["t"] / 1e6, entry["position_3d"], math.hypot(*body.get("velocity", [0.0, 0.0, 0.0]))))
    return path


def pose_path(entries, ref):
    """Each frame's rotation ([x, y, z, w]) and spin (radians/s) of `ref` from a body trace's entries, as path_of."""
    poses = []
    for entry in entries:
        if entry.get("id") != ref or entry.get("rendered"):
            continue
        body = (entry.get("bodies") or [{}])[0]
        poses.append((entry["t"] / 1e6, body.get("rotation", [0.0, 0.0, 0.0, 1.0]), body.get("spin", [0.0, 0.0, 0.0])))
    return poses


def tilt_degrees(rotation):
    """How far a body's up axis leans from the world's, whatever its heading: rotation [x, y, z, w]."""
    x, y, _, _ = rotation
    return math.degrees(math.acos(max(-1.0, min(1.0, 1.0 - 2.0 * (x * x + y * y)))))


def motion_seconds(path):
    """First move to rest: a measured pause (QUIET) ends the motion if every later position stays within REST_PATH of
    where the pause began. Jitter and a sub-unit settle after it are rest."""
    first = last = quiet_until = None
    later = []  # every position after the step being read
    for (t0, p0, _), (t1, p1, _) in reversed(list(zip(path, path[1:]))):
        if math.dist(p0, p1) > MOVE:
            fits = all(math.dist(p1, q) <= REST_PATH for q in later)
            if last is None or (fits and quiet_until is not None and quiet_until - t1 >= QUIET):
                last = t1
            first = t1
            quiet_until = None
        elif quiet_until is None:
            quiet_until = t1
        later.append(p1)
    return last - first if first is not None else 0.0


def worst_second(turns):
    """The most turn-backs within any one second: (count, starting at)."""
    best, start = (0, None), 0
    for end in range(len(turns)):
        while turns[end][0] - turns[start][0] > 1.0:
            start += 1
        if end - start + 1 > best[0]:
            best = (end - start + 1, turns[start][0])
    return best


def snaps(path):
    """[(seconds in, units)] of the path's frames that jump: a step over 4 units and 3 times the steps either side
    (a fall bends, a placement jumps)."""
    steps = [(t1, math.dist(p0, p1)) for (_, p0, *_), (t1, p1, *_) in zip(path, path[1:])]
    return [(round(t - path[0][0], 2), round(d, 1)) for (_, a), (t, d), (_, b) in zip(steps, steps[1:], steps[2:])
            if d > 4 and d > 3 * max(a, b, 0.5)]


def peak_over(path, frames):
    """Its highest speed over `frames` frames, units/s, by its 3D."""
    return max((math.dist(path[n][1], path[n + frames][1]) / (path[n + frames][0] - path[n][0])
                for n in range(len(path) - frames) if path[n + frames][0] - path[n][0] >= (frames - 1) * STEP / 2),
               default=0.0)


def measure(path):
    """One object's motion:
      moved      start to rest, units
      path       the way it went, units
      seconds    first move to rest, excluding tiny late corrections
      peak       its highest speed over five frames, units/s, by its 3D (its body's own peak is one step's impulse,
                 caught or not by where the frame fell; a keyframed body reads none)
      jump       the furthest one frame took it beyond what its speed allows (a teleport; flying, about 0)
      shake      visible reversals in its worst second"""
    if len(path) < 2:
        return None
    steps = [(t1, math.dist(p0, p1), [b - a for a, b in zip(p0, p1)], max(t1 - t0, STEP) * max(s0, s1))
             for (t0, p0, s0), (t1, p1, s1) in zip(path, path[1:])]
    # A keyframed body (held in another game) reads no speed when sampled though it moves evenly: a step is also
    # allowed twice what the steps around it took.
    def around(n):
        near = sorted(step for _, step, _, _ in steps[max(0, n - 2):n] + steps[n + 1:n + 3])
        return 2 * near[len(near) // 2] if len(near) >= 2 else 0.0
    steps = [(t, step, move, max(allowed, around(n))) for n, (t, step, move, allowed) in enumerate(steps)]
    visible = [(t, min(a, b)) for (t, a, da, _), (_, b, db, _) in zip(steps, steps[1:])
               if min(a, b) > SHAKE_MOVE and sum(x * y for x, y in zip(da, db)) / (a * b) < TURN]
    return {
        "moved": math.dist(path[0][1], path[-1][1]),
        "path": sum(step for _, step, _, _ in steps if step > MOVE),
        "seconds": motion_seconds(path),
        "peak": peak_over(path, 5),
        "jump": max((step - allowed for _, step, _, allowed in steps), default=0.0),
        "shake": worst_second(visible)[0],
        "rest": list(path[-1][1]),
    }


def measure_group(each):
    """Many objects as one (a pile, whose objects trade places run to run): the ways they went added up, and the most
    any of them did of the rest."""
    each = [m for m in each if m]
    if not each:
        return None
    return {"path": sum(m["path"] for m in each)} | {
        metric: max(m[metric] for m in each) for metric in ("seconds", "peak", "jump", "shake")}


def envelope(runs):
    """What each metric may be: about what it was in a vanilla game's runs, and no jump or shake anyone would see."""
    ranges = {"jump": [0.0, LOOSE_APART], "shake": [0, MAX_SHAKE]}
    for metric, floor in FLOORS.items():
        values = [run[metric] for run in runs if metric in run]
        if values:
            low, high = min(values), max(values)
            ranges[metric] = [max(0.0, low - max(floor, low * SHARE)), high + max(floor, high * SHARE)]
    return ranges


def compare(rounds, ranges):
    """Several rounds of one object against its envelope, as text; none: []. The middle round is judged: one odd roll
    is Havok's, a habit is ours."""
    off = []
    for metric, (low, high) in ranges.items():
        middle = statistics.median(r[metric] for r in rounds)
        if not low <= middle <= high:
            off.append(f"{metric} {middle:.1f} in the middle round of {len(rounds)} (expected {low:.1f} to {high:.1f})")
    return off


def slept_moving(entries, ref):
    """How often a reference's first body went from awake to asleep while it moved faster than 20 units/s: our
    island sleeps once took a carried or falling wheel along (physics.md, "When an island sleeps"). Havok's own sleep
    (counts over 5, references never HK_REAL_MAX as 60850 leaves them) can catch a rocking body near that speed and
    is not counted, nor a body that landed within the sleep's frame."""
    count, before = 0, None
    for entry in entries:
        if entry.get("id") != ref or not entry.get("bodies") or not entry["bodies"][0]:
            continue
        body = entry["bodies"][0]
        if before and before["awake"] and not body["awake"] and math.hypot(*before["velocity"]) > 20.0:
            count += not havok_slept(body) and not read_still(body)
        before = body
    return count


def read_still(body):
    """Whether the sleep's frame keeps a speed under StillToSleep's 2 units/s (Playback.cpp): DeactivateIsland
    sleeps no neighbour that fast, so the body had landed within the frame. A zero may be a cleared speed instead."""
    return 0 < math.hypot(*body["velocity"]) < 2.0


def havok_slept(body):
    """Whether a body's sleep was Havok's own count (62260 -> 61523), not a deactivate (60850): a count over 5 and
    stillness references it measured."""
    sleep = body.get("sleep")
    if not isinstance(sleep, dict) or not sleep.get("counts") or not sleep.get("fastest"):
        return False
    return max(sleep["counts"]) > 5 and max(sleep["fastest"]) < 1e30


def object_name(key, objects):
    """A trial's metrics key as words: a group, the carried or let go object, or an object by its place in the trial."""
    named = {"all": "the objects", "carried": "the carried object", "released": "the let go object"}
    return named.get(key) or (f"object {key} ({objects[int(key)]})" if key.isdigit() else key)


STACK_HORIZ = 6.0
MAX_TILT = 15.0


def staging_problem(trial, body_of):
    """Why a trial's carried or stacked objects, read one by one, do not stand as it stages them, else None."""
    if trial.get("carry") and (tilt := tilt_degrees(body_of(0)["rotation"])) > MAX_TILT:
        return f"the carried object rests tilted {tilt:.0f} degrees"
    items = trial["items"]
    for index, (_, along, side, *above) in enumerate(items):
        height = sum(above)
        if height <= 0:
            continue
        base_index = next((i for i, (_, a, s, *up) in enumerate(items) if not sum(up) and (a, s) == (along, side)), 0)
        body = body_of(index)
        below = body_of(base_index)
        pos, under = body["position"], below["position"]
        horiz = math.hypot(pos[0] - under[0], pos[1] - under[1])
        dz = pos[2] - under[2]
        stack_tilt = tilt_degrees(body["rotation"])
        if horiz > STACK_HORIZ or dz < height / 2 or stack_tilt > MAX_TILT:
            at = [round(x, 1) for x in pos]
            return f"stacked object {index} lay at {at} ({horiz:.1f} units off stack, dz {dz:.1f}, tilted {stack_tilt:.1f} degrees)"
    return None
