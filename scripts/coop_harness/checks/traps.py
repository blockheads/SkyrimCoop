"""Health changes, trap contacts and the guest horse's hit."""
import math

from . import Missing
from .bodies import position
from .inventory import equals, integer, number, point


def same_hanging_mace(host, guest, tolerance, turn):
    """After the swing each game settles the chain at its own angle (traps.md). Compare from the peg down."""
    if host.get("base") != 0x1B3C0 or guest.get("base") != host["base"]:
        return False
    nodes = [("Base01", 5), ("Pin", 4), *[(f"Link{i:02d}", 3) for i in range(11, 0, -1)], ("Mace01", 2)]
    chains = []
    for ref in (host, guest):
        bodies = ref.get("collision") or []
        if [(b.get("node"), b.get("motion")) for b in bodies] != nodes:
            return False
        if not all(b.get("in_world") is True and b.get("awake") is False for b in bodies):
            return False
        points = [point(b.get("position"), b["node"]) for b in bodies]
        if math.dist(points[0], points[2]) > tolerance:
            return False
        # Each link hangs twelve units below the previous one, even when the small offsets add up at the head.
        for (x, y, z), lower in zip(points[2:], points[3:]):
            if math.dist((x, y, z - 12), lower) > tolerance:
                return False
        chains.append(points)
    for i, (a, b) in enumerate(zip(*chains)):
        radius = max(0, i - 2) * 12
        if abs(a[2] - b[2]) > tolerance or math.dist(a, b) > max(tolerance, 2 * radius * math.sin(turn / 2)):
            return False
    return True


def standing(row):
    height = point(row["where"], "player")[2] - point(row["floor"], "floor")[2]
    return [f"player {height:.1f} above floor, expected within 60"] if abs(height) > 60 else []


def initial_health(value):
    start = number(value, "starting health")
    if start <= 0:
        raise Missing(f"already down at {start} health")
    return []


def damage(round_):
    """After walking or pulling, reset the reference health. A slow burn accumulates across polls."""
    initial_health(round_.get("before"))
    actions = round_.get("actions")
    if not isinstance(actions, list):
        raise Missing("missing approach or lever readings")
    watch = round_.get("watch")
    if not isinstance(watch, list) or not watch:
        raise Missing("no timed health observations")
    hits, last = [], round_["before"]
    for current in actions:
        now = number(current, "health after walking or pulling")
        if now < last - 0.5:
            hits.append(round(last - now, 1))
        last = now
    for current in watch:
        now = number(current, "health at the trap")
        if now < last - 0.5:
            hits.append(round(last - now, 1))
            last = now
        elif now > last:
            last = now
    return hits


def armed(lying, hanging, within=25.0):
    """Each of a trap's falling parts still hangs where the cell put it."""
    problems = []
    for ref, expected in hanging.items():
        key = f"{ref:X}" if isinstance(ref, int) else ref
        at = lying.get(key)
        if at is None:
            problems.append(f"{key} missing (expected {list(expected)})")
            continue
        gap = math.dist(point(at, key), expected)
        if gap > within:
            problems.append(f"{key} at {list(at)}, {gap:.0f} from {list(expected)}")
    return problems


def hurt(row):
    rounds, least = row["rounds"], row["least"]
    results = row["results"]
    if not rounds or len(results) != rounds or not 1 <= least <= rounds:
        raise Missing(f"need {least} hits over {rounds} rounds, observed {len(results)} rounds")
    misses, gaps = [], []
    for n, result in enumerate(results, 1):
        try:
            if not damage(result):
                misses.append(n)
        except Missing as error:
            gaps.append(f"round {n}: {error}")
    if rounds - len(misses) < least:
        label = "armed trap" if misses and all(results[n - 1].get("armed") for n in misses) else "trap"
        return [f"{label} missed rounds {misses}, needed damage in {least} of {rounds}"] + gaps
    if rounds - len(misses) - len(gaps) < least:
        raise Missing(" | ".join(gaps))
    return []


def contacts(events, limit, *, names=False):
    seen = []
    for event in events:
        if event["kind"] != "trap_hit":
            continue
        target = integer(event.get("target"), "trap target")
        kind = integer(event.get("type"), "trap contact")
        if not 0 <= kind <= 2:
            raise Missing(f"unknown trap contact {kind}")
        prefix = f"{integer(event.get('trap'), 'trap'):X} on " if names else ""
        seen.append(f"{prefix}{target:X}:{('start', 'stop', 'hit')[kind]}")
    return seen[:limit]


def hits(events, targets):
    for event in events:
        if event["kind"] == "hit":
            target = integer(event.get("target"), "hit target")
            if target in targets:
                yield target, integer(event.get("cause"), "hit cause")


def causes(events, target):
    return [cause for _, cause in hits(events, (target,))]


def horse_hit(row):
    causes = row.get("causes")
    if not isinstance(causes, list):
        raise Missing("horse hit events unavailable")
    for cause in causes:
        integer(cause, "horse hit cause")
    return [] if causes == [0] else [f"expected exactly one hit without an actor cause, got {causes}"]


def horse_hurt(row):
    problems = horse_hit(row)
    before, now = number(row.get("before"), "horse health before"), number(row.get("health"), "horse health")
    if now >= before - 0.5:
        problems.append(f"horse health {now} of {before}, expected loss > 0.5")
    return problems


def horse_copy(row):
    expected, actual = number(row["owner"], "owner health"), number(row["copy"], "copy health")
    return [] if abs(actual - expected) < 1 else [f"copy health {actual}, owner {expected}, expected gap < 1"]


def motion_readings(rows, motion):
    if not rows:
        raise Missing("no bodies to compare")
    problems = []
    for ref, body in rows.items():
        position(body, ref)
        actual = integer(body.get("motion"), f"{ref} motion")
        if motion is not None:
            problems += equals(actual, motion, f"{ref} motion")
    return problems


def as_host(row, within, like=None):
    host, guest = row["host"], row["guest"]
    problems = motion_readings(host, None)
    for ref, body in host.items():
        for label, other in (("guest", guest), ("before", like)):
            if other is None and label == "before":
                continue
            view = other.get(ref)
            if view is None and label == "guest":
                problems.append(f"{ref} has no body in the guest's game")
                continue
            gap = math.dist(position(body), position(view, f"{label} {ref}"))
            problems += equals(view.get("motion"), body["motion"], f"{ref} {label} motion")
            if gap > within:
                problems.append(f"{ref} {label} {gap:.2f} from host, expected within {within}")
    return problems
