"""Evidence from a guest action that would look the same if the input never reached the host."""
from . import Missing
from .session import differences, field


def identity(row):
    actor, life = field(row, "actor", int), field(row, "life", int)
    if actor <= 0 or life <= 0:
        raise Missing(f"incomplete actor or life {row}")
    return dict(actor=actor, life=life)


def window(row):
    if field(row, "truncated", bool):
        raise Missing("the start of the capture was lost")
    if field(row, "world", int) <= 0 or field(row, "player_id", int) == field(row, "host_id", int):
        raise Missing("need a guest in the host's world")
    identity(field(row, "local", dict))
    for event in field(row, "rows", list):
        field(event, "type", str)


def refusal(row, kind, target):
    """Match the request, both lives and the response. A grant followed by a stop is different."""
    if kind == "ride":
        action, reply, who, what, serial = "RequestRide", "NotifyRideRefused", "rider", "horse", "press"
        outcome = dict(reason="Changed")
    elif kind == "pair":
        action, reply, who, what, serial = "RequestPair", "NotifyPair", "attacker", "victim", "swing"
        outcome = dict(phase="Retired", id=0, starter=row["player_id"])
    else:
        raise ValueError(kind)

    events = [e for e in row["rows"] if e["type"] in (action, reply)]
    sequence = [e["type"] for e in events]
    if sequence != [action, reply]:
        return [f"expected {action} then {reply}, observed {sequence}"]
    sent, answer = events
    expected = {who: row["local"], what: identity(target)}
    problems = differences(sent, expected, f"{action} ")
    expected[serial] = field(sent, serial, int)
    if kind == "ride":
        expected["ride_seen"] = field(sent, "ride_seen", int)
    return problems + differences(answer, expected | outcome, f"{reply} ")


DEPARTURES = {"Depart", "Door", "Fast", "Gather", "Forced", "Story"}


def departures(row):
    moves = []
    for message in row["rows"]:
        if message["type"] == "PartyTravelRequest" and field(message, "event", str) in DEPARTURES:
            moves.append(message)
    return moves


def guest_door(row):
    moves = departures(row)
    if len(moves) != 1:
        return [f"expected one guest departure, got {len(moves)}"]
    door, = moves
    problems = differences(door, dict(event="Door", trip=0, body=row["local"]), "activation ")
    if problems:
        return problems
    return follow(row, "Start", row["player_id"], door)


def host_vision(row):
    if moves := departures(row):
        return [f"guest tried to lead the vision with {moves}"]
    return follow(row, "Story", row["host_id"])


def follow(row, order, leader, departure=None):
    """Match one departure to its order and actual arrival, ignoring unrelated trips."""
    rows = row["rows"]
    for index, message in enumerate(rows):
        if message["type"] != "NotifyPartyTravel" or field(message, "order", str) != order:
            continue
        trip, number = field(message, "trip", int), field(message, "number", int)
        if field(message, "leader", int) != leader or not trip:
            continue
        if departure and (number != field(departure, "number", int) or index <= rows.index(departure)):
            continue
        settled = None
        for step in rows[index + 1:]:
            if step.get("trip") != trip or step.get("number") != number:
                continue
            if step["type"] == "NotifyPartyTravel" and step.get("order") == "Settle" and step.get("leader") == leader:
                settled = field(step, "target", dict)
            if step["type"] != "PartyTravelRequest" or step.get("event") != "Arrived":
                continue
            if step.get("body") != row["local"]:
                return ["another character reported arrival"]
            # Only followers receive Settle. A load door may land away from its requested marker.
            if departure:
                return []
            if settled is None:
                return [f"arrival before the host settled trip {trip}"]
            expected = {"space": field(settled, "space", int)}
            if not expected["space"]:
                expected["cell"] = field(settled, "cell", int)
            return differences(field(step, "target", dict), expected, "guest arrival ")
    return [f"no complete {order} trip led by player {leader}"]


def door_events(rows, door):
    """Only the guest's own character should have activated this door."""
    def activators(events):
        return [field(e, "by", int) for e in events if e["kind"] == "activate" and field(e, "object", int) == door]

    return differences({name: activators(events) for name, events in rows.items()}, dict(host=[], guest=[0x14]),
                       f"door {door:X} activated by ")
