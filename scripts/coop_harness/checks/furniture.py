"""A player in furniture, and a sawmill driven by its worker."""
from . import Missing
from .inventory import number
from .session import differences


def sits(row, original, state):
    """The same copy follows both ways. A respawned one starts in its owner's state and proves nothing."""
    if row.get("copy") is None:
        return ["no copy of the player"]
    return differences(row, dict(copy=original, sit=state))


def in_step(samples, limit):
    """The guest's log may trail the host's for less than `limit` seconds at a time."""
    problems, apart, last = [], None, None
    for row in samples:
        at = number(row.get("at"), "sample time")
        if row.get("host") is None or row.get("guest") is None:
            raise Missing(f"unreadable mill state {row}")
        if last is not None and at - last >= limit:
            raise Missing(f"{at - last:.1f} s without a reading of both mills")
        last = at
        if row["host"] == row["guest"]:
            apart = None
            continue
        apart = at if apart is None else apart
        if at - apart >= limit:
            problems.append(f"guest's log at {row['guest']!r}, host's at {row['host']!r}, apart for {at - apart:.1f} s")
            apart = at
    if last is None:
        raise Missing("no mill samples")
    return problems
