"""How a physics object moved, as numbers a vanilla game sets the range for (docs/design/physics-sync.md, "The vanilla
baseline"). Pure: a body trace's samples in, metrics out; no games.

A path is [(seconds, position, speed)] of one reference in one game, in order: its 3D each frame and its body's speed.
"""
import math
import statistics

from .common import FLOAT_TOLERANCE

MOVE = 0.05       # units a frame: smaller steps are rest
REST_PATH = 0.5   # wait_for_pile checks resting positions in half-unit bins
QUIET = 0.3       # seconds of observed rest, the duration floor in envelope
STEP = 2 / 60     # Havok steps 1/60 s, sometimes twice in a frame: a frame's move is at most its speed over this
TURN = -0.5       # cosine between two frames' moves: below it the second turns back on the first
SHAKE_MOVE = 0.5  # visible reversal on both legs, shared with RagdollTrace
MAX_SHAKE = 6     # visible reversals in any one second
EVERY_ROUND = ("jump", "turns")   # wrong whenever it happens: a teleport, a shake
# How far past vanilla's own rounds a bound lies, as a share of the bound: a tenth, and a quarter for the time to rest,
# which vanilla itself varies that much from one push to the next. With a quarter for the speed too, a game a quarter
# slower mostly passed.
MARGINS = {"seconds": 0.25}
# A hop in one frame under this is not seen: what body_problems (comparisons.py) calls a body visibly off its place.
VISIBLE_JUMP = FLOAT_TOLERANCE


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
    where the pause began (wait_for_pile's half-unit bins). Jitter and a sub-unit settle after it are rest."""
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


def frame_ms(entries, ref):
    """How long its game took for a frame, in the middle one, by a body traced in each. 0: not traced."""
    times = [entry["t"] for entry in entries if entry.get("id") == ref and not entry.get("rendered")]
    return statistics.median(after - before for before, after in zip(times, times[1:])) / 1000 if len(times) > 1 else 0.0


def peak_over(path, frames):
    """Its highest speed over `frames` frames, units/s, by its 3D."""
    return max((math.dist(path[n][1], path[n + frames][1]) / (path[n + frames][0] - path[n][0])
                for n in range(len(path) - frames) if path[n + frames][0] - path[n][0] >= (frames - 1) * STEP / 2),
               default=0.0)


def speed_over(path, seconds=1 / 6):
    """Its highest speed over `seconds`, by its 3D. Two games draw at different rates: ten frames were 0.17 s in one and
    0.27 s in the other."""
    best, end = 0.0, 1
    for t, start, _ in path:
        while end < len(path) and path[end][0] < t + seconds:
            end += 1
        if end == len(path):
            break
        (t0, p0, _), (t1, p1, _) = path[end - 1], path[end]
        share = (t + seconds - t0) / (t1 - t0)
        best = max(best, math.dist(start, [a + (b - a) * share for a, b in zip(p0, p1)]) / seconds)
    return best


def measure(path):
    """One object's motion:
      moved      start to rest, units
      path       the way it went, units
      seconds    first move to rest, excluding tiny late corrections
      peak       its highest speed over five frames, units/s, by its 3D (its body's own peak is one step's impulse,
                 caught or not by where the frame fell; a keyframed body reads none)
      speed      its highest over a sixth of a second (speed_over)
      jump       the furthest one frame took it beyond what its speed allows (a teleport; flying, about 0)
      turns      frames whose move turned back on the one before, including small contacts
      visible_turns, shake    visible reversals in the whole path and in its worst second"""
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
    covered = peak_over(path, 5)
    turns = 0
    visible = []
    for (t, a, da, _), (_, b, db, _) in zip(steps, steps[1:]):
        if a > MOVE and b > MOVE and sum(x * y for x, y in zip(da, db)) / (a * b) < TURN:
            turns += 1
            if min(a, b) > SHAKE_MOVE:
                visible.append((t, min(a, b)))
    return {
        "moved": math.dist(path[0][1], path[-1][1]),
        "path": sum(step for _, step, _, _ in steps if step > MOVE),
        "seconds": motion_seconds(path),
        "peak": covered,
        "speed": speed_over(path),
        "jump": max((step - allowed for _, step, _, allowed in steps), default=0.0),
        "turns": turns,
        "visible_turns": len(visible),
        "shake": worst_second(visible)[0],
        "rest": list(path[-1][1]),
    }


def measure_group(each):
    """Many objects as one (a pile, whose objects trade places run to run): the worst jump, shake and speed, the
    longest any moved, the ways added up, and how many moved at all (`moved`)."""
    each = [m for m in each if m]
    if not each:
        return None
    return {
        "moved": sum(1 for m in each if m["moved"] > 5.0),
        "path": sum(m["path"] for m in each),
        "seconds": max(m["seconds"] for m in each),
        "peak": max(m["peak"] for m in each),
        "speed": max(m["speed"] for m in each),
        "jump": max(m["jump"] for m in each),
        "turns": max(m["turns"] for m in each),
        "visible_turns": max(m["visible_turns"] for m in each),
        "shake": max(m["shake"] for m in each),
    }


def envelope(runs):
    """The range of each metric over a vanilla game's runs, widened each way by a quarter of its spread, at least the
    metric's floor, and (how far, how long, how fast) at least a share of the bound: Havok is not repeatable, so a
    co-op game is held to the range, not to a number. The share is a tenth (two samples of 20 rounds of one game with
    no session differ from each other by more than that: 3 to 13 of 20 rounds of one outside the other's ranges), or
    MARGINS'."""
    floors = {"moved": 5.0, "path": 5.0, "seconds": QUIET, "peak": 15.0, "jump": 1.0, "turns": 2, "fell": 5.0}
    ranges = {}
    for metric, floor in floors.items():
        values = [run[metric] for run in runs if run and metric in run]
        if not values:
            continue
        low, high = min(values), max(values)
        slack = max((high - low) * 0.25, floor)
        relative = 0.0 if metric in EVERY_ROUND else MARGINS.get(metric, 0.10)
        ranges[metric] = [max(0.0, low - max(slack, low * relative)), high + max(slack, high * relative)]
    return ranges


def outside(metrics, ranges):
    """The metrics outside the vanilla range, as text; none: []."""
    off = []
    for metric, (low, high) in ranges.items():
        value = metrics[metric]
        if not low <= value <= high:
            off.append(f"{metric} {value:.1f} (vanilla {low:.1f} to {high:.1f})")
    return off


def limits(ranges, baseline):
    """The highest jump and turns of any object of any trial in `baseline` (a frame's excess and a body rocking as it
    settles are the engine's, whatever the objects): what vanilla does to any of them, not to one. A jump is also
    allowed up to VISIBLE_JUMP: under it nobody sees one."""
    limit = {metric: max(r[metric][1] for r in ranges.values() if metric in r) for metric in EVERY_ROUND}
    for trial in baseline.values():
        for metric in EVERY_ROUND:
            limit[metric] = max([limit[metric]] + [r[metric][1] for r in trial["ranges"].values() if metric in r])
    limit["jump"] = max(limit["jump"], VISIBLE_JUMP)
    return limit


def compare(rounds, ranges, limit):
    """Several rounds of one object against vanilla, as text; none: []. Every round's jump and turns are inside the
    trial's limits; of how far, how long and how fast, the middle round is inside vanilla's range: one odd roll is
    Havok (a single vanilla round is outside another twenty's ranges one time in five), a habit is ours."""
    rounds = [r for r in rounds if r]
    if not rounds:
        return ["never moved"]
    off = []
    for metric in EVERY_ROUND:
        # Earlier recordings have only the total, including small contacts.
        key = "visible_turns" if metric == "turns" else metric
        worst = max(r.get(key, r[metric]) for r in rounds)
        if worst > limit[metric]:
            off.append(f"{metric} {worst:.1f} (up to {limit[metric]:.1f} allowed)")
    shake = max(r.get("shake", 0) for r in rounds)
    if shake > MAX_SHAKE:
        off.append(f"{shake} visible turns in one second (up to {MAX_SHAKE} allowed)")
    for metric, (low, high) in ranges.items():
        if metric in EVERY_ROUND:
            continue
        middle = statistics.median(r[metric] for r in rounds)
        if not low <= middle <= high:
            off.append(f"{metric} {middle:.1f} in the middle round of {len(rounds)} (vanilla {low:.1f} to {high:.1f})")
    return off


# A copy's time starts on local contact about 0.1 s after its owner's and ends easing into the rest 0.2 s behind it
# (push_mixed: 0.12 to 0.24 s longer): its middle round may run this much past vanilla's longest.
COPY_LAG = 0.3
MOVED_FLOOR = 5.0  # envelope's floor for moved: an owner's object that went less did not move


def against_owner(copies, owners, group=False):
    """How fast a copy moved against its owner's game in the same rounds, as text; none: []: it plays its owner's
    samples, not vanilla's. In the middle round its `speed` is within a quarter of its owner's, at least the peak's
    floor (envelope's). A round its owner's object did not move in (a blip that came back) is not judged: `moved` is
    how many moved in a group."""
    pairs = [(copy["speed"], owner["speed"]) for copy, owner in zip(copies, owners)
             if owner["moved"] >= (1 if group else MOVED_FLOOR)]
    if not pairs or statistics.median(abs(copy - owner) / max(owner * 0.25, 15.0) for copy, owner in pairs) <= 1:
        return []
    return ["speed over 1/6 s more than a quarter off its owner's in the middle round: "
            + ", ".join(f"{copy:.0f} for {owner:.0f}" for copy, owner in pairs)]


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


LEVEL_TILT = 0.1
STACK_HORIZ = 6.0
STACK_TILT = 15.0


def staging_problem(trial, body_of):
    """Why a trial's objects, read one by one, do not lie as it stages them, else None."""
    tilt = None
    if trial.get("carry"):
        tilt = tilt_degrees(body_of(0)["rotation"])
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
        if horiz > STACK_HORIZ or dz < height / 2 or stack_tilt > STACK_TILT:
            at = [round(x, 1) for x in pos]
            return f"stacked object {index} lay at {at} ({horiz:.1f} units off stack, dz {dz:.1f}, tilted {stack_tilt:.1f} degrees)"
    if tilt is not None and tilt >= LEVEL_TILT:
        return f"the carried object rests tilted {tilt:.2f} degrees"
    return None
