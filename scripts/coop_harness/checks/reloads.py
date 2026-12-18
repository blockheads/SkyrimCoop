"""Both games play on after a load, with the follower beside its guest and nothing lost."""
from . import compare_each, findings
from .dialogue import after_frames
from .inventory import equals
from .session import field

PLAYERS = ("host", "guest")


def progress(row):
    """Skyrim froze after some loads. Each game must advance more than 300 frames."""
    return [f"[{who}] {p}" for who in PLAYERS
            for p in after_frames(field(row.get("now"), who, int), field(row.get("before"), who, int), 300)]


def normal_speed(row):
    """Two games can agree on a slowed clock. After a load both run at 1."""
    problems, gaps = [], []
    for who in PLAYERS:
        rate = row.get(who)
        if type(rate) not in (int, float):
            gaps.append(f"[{who}] clock rate unread")
        elif abs(rate - 1) > 0.01:
            problems.append(f"[{who}] clock runs at {rate:.2f}")
    return findings(problems, gaps)


def inventory(row):
    return compare_each(PLAYERS, lambda who: _bag(row, who))


def _bag(row, who):
    before, after = field(row.get("before"), who, dict), field(row.get("after"), who, dict)
    problems, gaps = [], []
    for item in sorted(before.keys() | after.keys()):
        if any(type(bag[item]) is not int for bag in (before, after) if item in bag):
            gaps.append(f"[{who}] item {item} has an unreadable count")
        elif before.get(item) != after.get(item):
            problems.append(f"[{who}] item {item} changed from {before.get(item)} to {after.get(item)}")
    return findings(problems, gaps)


def beside_guest(row):
    problems = [f"{name} absent on host" for name in ("follower", "guest") if not field(row, name, dict)]
    if problems:
        return problems
    guest = field(row["guest"], "cell", int)
    if not guest:
        return ["guest copy in transit"]
    return equals(row["follower"].get("cell"), guest, "follower cell")
