"""Comparisons shared by a recorded step and its interactive equivalent."""
import math

from . import Missing


def number(value):
    return type(value) in (int, float) and math.isfinite(value)


def equal(value, expected):
    # False and zero are distinct in the native protocol.
    return value == expected and isinstance(value, bool) == isinstance(expected, bool)


def values(rows, expected, field="value"):
    """Missing observations cannot agree, even when both are missing."""
    if not rows or any(value is None for value in rows.values()):
        raise Missing(f"no {field} reading in {rows}")
    if expected is None:
        if len(rows) < 2:
            raise Missing(f"need both games to compare {field}")
        expected = rows["host"]
    return [f"[{who}] {field} is {value!r}, expected {expected!r}" for who, value in rows.items()
            if not equal(value, expected)]


def actor(rows, field, expected, targets):
    if any(value is None for value in rows.values()):
        raise Missing(f"missing {field}: {rows}")
    if targets:
        return [f"[{who}] {field} is {value!r}, expected {expected} ({targets[who]})"
                for who, value in rows.items() if value not in targets[who]]
    if expected == "set":
        return [f"[{who}] {field} is unset ({value!r})" for who, value in rows.items() if not value]
    if isinstance(expected, float):
        return player(rows, field, expected, 1e-3 * max(1.0, abs(expected)))
    if expected is None and field == "equipment":
        # Worn stacks have no order. The order of hands and every other list matters.
        rows = {who: sorted(value) for who, value in rows.items()}
    return values(rows, expected, field)


def player(rows, field, expected, within):
    def agrees(value):
        if number(expected):
            return number(value) and abs(value - expected) <= within
        if isinstance(expected, list) and all(map(number, expected)):
            return (isinstance(value, list) and len(value) == len(expected)
                    and all(number(a) and abs(a - b) <= within for a, b in zip(value, expected)))
        return equal(value, expected)

    if any(value is None for value in rows.values()):
        raise Missing(f"missing {field}: {rows}")
    return [f"[{who}] {field} is {value!r}, expected {expected!r}" for who, value in rows.items() if not agrees(value)]


def graphs(rows, field, expected):
    if not all(rows.values()):
        raise Missing(f"no graph read in {[who for who, row in rows.items() if not row]}")
    if field:
        return values({who: row.get(field) for who, row in rows.items()}, expected, field)
    return [f"{key}: host {rows['host'].get(key)!r}, guest {rows['guest'].get(key)!r}"
            for key in sorted(rows["host"].keys() | rows["guest"].keys())
            if key not in rows["host"] or key not in rows["guest"]
            or not equal(rows["host"][key], rows["guest"][key])]


def bounty(rows, minimum):
    problems = values(rows, None, "bounty")
    if rows["host"] < minimum:
        problems.append(f"[host] bounty {rows['host']}, expected at least {minimum}")
    return problems


def party_names(rows):
    return [f"[{who}] expected every stack tagged [Q], found {names}"
            for who, names in rows.items() if not names or not all(name.startswith("[Q] ") for name in names)]


def carried(counts, expected):
    if len(counts) != 4 or any(type(n) is not int for n in counts.values()):
        raise Missing(f"need both players and copies: {counts}")
    return values(counts, expected, "carried")


def weather(row, *, shown=False, fading=False, previous=None):
    guest, want = row["guest"], row["want"]
    issues = []
    if guest["override"] != want:
        issues.append(f"holds {guest['override']:X}, expected {want:X}")
    if (shown or fading) and guest["weather"] != want:
        issues.append(f"shows {guest['weather']:X}, expected {want:X}")
    if shown and (guest["last"] or not guest["allowed"]):
        issues.append(f"region {guest['region']:X} allowed={guest['allowed']}, fading from {guest['last']:X}")
    if fading and (not guest["last"] or guest["pct"] >= 1.0):
        issues.append(f"expected a fade, last {guest['last']:X} at {guest['pct']:.2f}")
    if previous is not None and guest["last"] != previous:
        issues.append(f"fading from {guest['last']:X}, expected {previous:X}")
    return issues


def crosshair(row, ref):
    if type(row.get("crosshair")) is not int:
        raise Missing("no crosshair reading")
    if row["crosshair"] == ref:
        return []
    looking = row.get("looking") or {}
    hit = f"{looking['ref']:X} at {looking['distance']:.0f} units" if looking.get("hit") else "nothing"
    return [f"crosshair is on {row['crosshair']:X}, expected {ref:X}. The camera's ray hits {hit}"]


def places(rows, within, target=None):
    absent = [f"[{who}] reference absent" for who, place in rows.items() if place is None]
    if absent:
        return absent
    if target is not None:
        return position(next(iter(rows.values())), target, within)
    return position(rows["guest"], rows["host"], within)


def position(place, target, within):
    for point in (place, target):
        if not isinstance(point, (list, tuple)) or len(point) != 3 or not all(map(number, point)):
            raise Missing(f"invalid position {point!r}")
    gap = math.dist(place, target)
    return [] if gap <= within else [f"{gap:.1f} units apart (at most {within}): {place} vs {target}"]


def stream(row, owner, minimum, seconds):
    def needed(updates):
        # A distant graph may step only once per fAnimInterpMaxTime (0.25 s).
        return max(1, math.ceil(4 * seconds), math.ceil(0.9 * updates))

    issues = []
    if owner is not None:
        count = row["by_owner"].get(owner, 0)
        updates = row["owner_updates"].get(owner, 0)
        if count < needed(updates):
            issues.append(f"its copy's graph compared on {count} of its owner's {updates} updates, "
                          f"{needed(updates)} needed (on its owner's stream: {row['copies']})")
    through = sum(count >= needed(updates) for count, updates in row["coverage"].values())
    if through < minimum:
        issues.append(f"{through} copies compared through the window, {minimum} needed (compared, owner's updates): {row['coverage']}")
    return issues
