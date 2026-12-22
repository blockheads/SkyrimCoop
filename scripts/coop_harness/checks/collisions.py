"""A staged lane, the objects' paths and each game's results against vanilla."""
import math

from . import Missing
from .bodies import position
from .inventory import equals, integer, number, point


def lane(row, away):
    me, at = point(row["player"], "walker"), position(row["first"])
    along = sum((at[i] - me[i]) * away[i] for i in range(2)) / (math.dist(me[:2], at[:2]) or 1.0)
    if along < 0.9:
        degrees = math.degrees(math.acos(max(-1.0, min(1.0, along))))
        return [f"no clear spot behind the objects, walker {degrees:.0f} degrees off the lane"]
    return []


def still(row):
    if not row["positions"]:
        raise Missing("no objects on the lane")
    if row["seconds"] < 1:
        moved = f" (last moved: {', '.join(row['moved'])})" if row.get("moved") else ""
        return [f"objects stationary for {row['seconds']:.2f}s, expected 1s{moved}"]
    return []


def paths(entries, refs, label, *, minimum=6):
    """BodyTrace stamps every object in one frame with the same time. A lost object breaks its path."""
    if not isinstance(entries, list):
        raise Missing(f"{label} missing trace")
    times = {ref: [] for ref in refs}
    if len(times) != len(refs) or not times:
        raise Missing(f"{label} empty or duplicate objects")
    for entry in entries:
        if not isinstance(entry, dict):
            raise Missing(f"{label} unreadable trace entry")
        ref = integer(entry.get("id"), "trace form")
        if ref not in times or entry.get("rendered"):
            continue
        key = f"{label} {ref:X}"
        t = integer(entry.get("t"), f"{key} time")
        if times[ref] and t <= times[ref][-1]:
            raise Missing(f"{key} trace out of order at {t}")
        times[ref].append(t)
        point(entry.get("position_3d"), f"{key} model")
        parts = entry.get("bodies")
        if not isinstance(parts, list) or not parts or not isinstance(parts[0], dict):
            raise Missing(f"{key} has no body at {t}")
        point(parts[0].get("velocity"), f"{key} velocity")
        if type(parts[0].get("awake")) is not bool:
            raise Missing(f"{key} missing sleep state at {t}")
    for ref, stamps in times.items():
        # Peak speed spans five intervals, a snap needs the steps on both sides.
        if len(stamps) < minimum or stamps != times[refs[0]]:
            raise Missing(f"{label} incomplete trace for {ref:X} ({len(stamps)} frames)")


def movement(row):
    problems = []
    for game, distances in row.items():
        if not distances:
            raise Missing(f"[{game}] no paths measured")
        if max(number(d, "displacement") for d in distances) < 1:
            problems.append(f"[{game}] the walker moved none of the objects")
    if not row:
        raise Missing("no collision measurements")
    return problems


def baseline(row, keys, items):
    if not isinstance(row, dict) or row.get("items") != items:
        raise Missing("missing vanilla trial or different objects on the lane")
    ranges = row.get("ranges")
    if not isinstance(ranges, dict) or set(ranges) != keys:
        raise Missing(f"expected vanilla measurements for {sorted(keys)}")
    for key, bounds in ranges.items():
        required = {"jump", "turns", "moved", "path", "peak", "seconds"}
        if key == "released":
            required.add("fell")
        if not isinstance(bounds, dict) or not required.issubset(bounds):
            raise Missing(f"incomplete vanilla measurements for {key}")
        for metric, pair in bounds.items():
            if not isinstance(pair, list) or len(pair) != 2 or number(pair[0], metric) > number(pair[1], metric):
                raise Missing(f"invalid vanilla range for {key} {metric}")
    return []


def round_problems(run, count, within, released, carried=False):
    objects, rests = run.get("objects"), run.get("rests")
    if not count or not isinstance(objects, list) or len(objects) != count or not isinstance(rests, dict):
        raise Missing(f"expected {count} objects and their rests")
    problems = equals(run.get("held_to_the_end"), True, "held through walk") if carried else []
    for game in ("host", "client"):
        places = rests.get(game)
        if not isinstance(places, list) or len(places) != count:
            raise Missing(f"[{game}] expected {count} resting positions")
        if released or "slept_moving" in run:
            if not isinstance(run.get("slept_moving"), dict):
                raise Missing("no sleep transitions measured")
            slept = integer(run["slept_moving"].get(game), f"{game} sleep transitions")
            if slept:
                problems.append(f"[{game}] the released object was put to sleep {slept} times while moving")
    for i, label in enumerate(objects):
        host, guest = (point(rests[g][i], f"{g} {label} rest") for g in ("host", "client"))
        if (apart := math.dist(host, guest)) > within:
            problems.append(f"object {i} ({label}) rests {apart:.1f} units apart on the two games")
    return problems


def measurements(runs, game, key, bounds):
    values, gaps = [], []
    for n, run in enumerate(runs, 1):
        label = f"round {n} [{game}] {key}"
        try:
            if not isinstance(run.get(game), dict) or not isinstance(run[game].get(key), dict):
                raise Missing(f"{label} has no measurements")
            row = run[game][key]
            for metric in bounds:
                number(row.get(metric), f"{label} {metric}")
            if "visible_turns" in row or "shake" in row:
                visible = integer(row.get("visible_turns"), f"{label} visible turns")
                shake = integer(row.get("shake"), f"{label} visible turns in one second")
                if not 0 <= shake <= visible <= integer(row.get("turns"), f"{label} turns"):
                    raise Missing(f"{label} inconsistent reversal counts")
            values.append(row)
        except Missing as error:
            gaps.append(str(error))
    return values, gaps
