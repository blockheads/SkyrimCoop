"""The solo horse and its native seat before the first session exists."""
from . import Missing, population
from .inventory import point
from .session import differences, field


def ready(row):
    horse = row.get("horse")
    if horse is None:
        return ["expected one newly placed horse"]
    problems = differences(horse, dict(mode="local", model=True, dead=False), "horse ")
    if "root" not in horse:
        raise Missing("no root reading for the solo horse")
    if horse["root"] is None:
        problems.append("solo horse has no rendered root")
    if problems:
        return problems
    point(horse["root"], "horse root")
    point(horse.get("position"), "horse position")
    field(horse, "yaw", int, float)
    for key in ("form", "handle"):
        if not field(horse, key, int):
            raise Missing(f"solo horse has no {key}")
    return differences(row, {"fade_state": 0}, "horse ")


def offered(row):
    """Skyrim's own test before a ride (38706). It drops a press on a horse that fails it."""
    return differences(row, {"player_can_ride": True}, "horse ")


def link_problems(row):
    return differences(row, dict(sit=3, riding=True, changing=False, ridden=True))


def seated(row):
    problems = link_problems(row)
    # The game may have no readable graph yet while the rider is still approaching.
    if problems:
        return problems
    return differences(row, dict(bIsRiding=True, bIsSynced=False, horse_synced=False))


def original(horse, solo):
    return differences(horse, {key: field(solo, key, int) for key in ("form", "handle")}, "host horse ")


def shared(host, guest, horse):
    copy = population.representative(host, guest, horse)
    problems = population.tracking(horse, copy, "horse")
    if copy and field(copy, "graph_tick", int) <= 0:
        problems.append("guest horse graph has not played")
    return problems
