"""Take All, a visible menu and both games' container contents."""
from . import Missing
from .inventory import counts, equals, integer, number
from .pickup import PLAYERS, view


def settled(row):
    return equals(row.get("carried"), integer(row.get("expected"), "shared bag"), "native bag")


def contents(rows, held, carried=None, *, check_guest=False):
    """The guest refreshes on open. A menu reader can block native bag counts."""
    actual, expected = {}, {}
    for who in PLAYERS:
        row = view(rows, who)
        if who == "host" or check_guest:
            actual[f"{who} chest"] = row.get("held")
            expected[f"{who} chest"] = held
        if carried is not None:
            for key in ("carried", "expected"):
                actual[f"{who} {key}"] = row.get(key)
                expected[f"{who} {key}"] = carried[who]
    return counts(actual, expected)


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


def no_rolls(items, roll):
    if not isinstance(items, dict):
        raise Missing("unreadable chest")
    if roll not in items and str(roll) not in items:
        return []
    count = integer(items.get(roll, items.get(str(roll))), "chest sweet rolls")
    return [f"chest holds {count} sweet rolls"]
