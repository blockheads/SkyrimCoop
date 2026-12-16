"""Take All, a visible menu and both games' container contents."""
from . import Missing, compare_each
from .inventory import equals, integer, number


def settled(rows):
    """Each player's native bag agrees with its shared record."""
    return compare_each(rows, lambda who: equals(rows[who].get("carried"),
                                                 integer(rows[who].get("expected"), f"{who} shared bag"),
                                                 f"{who} native bag"))


def held(rows, count):
    return compare_each(rows, lambda who: equals(rows[who].get("held"), count, f"{who} chest"))


def carried(rows, counts):
    """The native bag and the shared record of each player."""
    reads = [(who, key) for who in counts for key in ("carried", "expected")]
    return compare_each(reads, lambda read: equals(rows[read[0]].get(read[1]), counts[read[0]], " ".join(read)))


def lists(value, shown):
    if number(value, "inventory list state") not in shown:
        return [f"list state {value}, expected one of {shown}"]
    return []


def item_counts(items, who):
    # JSON object keys are strings after replay.
    if not isinstance(items, dict):
        raise Missing(f"{who} container contents unavailable")
    result = {}
    for key, value in items.items():
        item = int(key) if isinstance(key, str) and key.isdecimal() else integer(key, f"{who} item id")
        result[item] = integer(value, f"{who} item {key}")
    return result


def item_differences(a, b, a_name="host", b_name="guest"):
    problems = []
    left, right = item_counts(a, a_name), item_counts(b, b_name)
    for item in sorted(set(left) | set(right)):
        if left.get(item, 0) != right.get(item, 0):
            problems.append(f"{item:X}: {left.get(item, 0)} ({a_name}) vs {right.get(item, 0)} ({b_name})")
    return problems


def agreement(row):
    return item_differences(row.get("host"), row.get("guest"))
