"""Follower dialogue, native aliases, pathing and player positions."""
import math

from . import Missing, dialogue
from .combat import moved
from .inventory import menu_state, number, point
from .population import one
from .session import differences, field


def agreement(rows, forms, slot, leader, target, *, waiting=False, dismissed=False):
    host, guest = (field(rows, who, dict) for who in ("host", "guest"))
    # An unavailable actor has a valid ready=false reply with no other fields.
    problems = [f"[{who}] follower not ready" for who in ("host", "guest") if not field(rows[who], "ready", bool)]
    if problems:
        return problems
    body = {key: field(host, key, int) for key in ("subject", "life")}
    if not body["subject"]:
        problems.append("no follower subject")
    problems += differences(guest, body, "[guest] ")
    expected = field(rows[leader], "player", int) if leader else 0
    if leader and not expected:
        problems.append(f"no {leader} player subject")
    for who in ("host", "guest"):
        problems += differences(rows[who], dict(member=not dismissed, leader=expected, waiting=waiting), f"[{who}] ")
    problems += differences(host, {slot: 0 if dismissed else forms["host"], "teammate": not dismissed}, "[host] ")
    if not dismissed:
        if bool(field(host, "wait_value", int, float)) != waiting:
            problems.append(f"native Wait value {host['wait_value']}, expected waiting={waiting}")
        if not waiting:
            if not target:
                problems.append("no unique guest player copy to follow")
            else:
                problems += differences(host, dict(following=target), "[host] ")
    return problems


def leader_form(actors, subject):
    player = one(actors, "subject", subject)
    if player and field(player, "mode", str) == "copy":
        return field(player, "form", int)


def closed(rows):
    return [p for who in ("host", "guest")
            for p in differences(field(rows.get(who), "shared", dict), dict(id=0), f"[{who}] conversation ")]


def option_index(state, topic, info):
    for index, option in enumerate(field(state, "options", list)):
        if field(option, "topic", int) == topic and (info is None or field(option, "info", int) == info):
            return index


def offers(state, speaker, topic, info):
    problems = dialogue.talking(state, speaker) + dialogue.pick_ready(state)
    if dialogue.cursor(state) < 0:
        problems.append("no highlighted option")
    if option_index(state, topic, info) is None:
        problems.append(f"no topic {topic:X} (INFO {info})")
    return problems


def highlighted(state, speaker, topic, info):
    problems = offers(state, speaker, topic, info)
    index = dialogue.cursor(state)
    options = field(state, "options", list)
    if not 0 <= index < len(options):
        return problems + [f"highlight outside the list at {index}"]
    expected = dict(topic=topic)
    if info is not None:
        expected["info"] = info
    return problems + differences(options[index], expected, "highlighted ")


def trade(row):
    problems = menu_state(row.get("menus"), "ContainerMenu", False)
    leader = field(row.get("host"), "player", int)
    if not leader:
        problems.append("host player has no subject")
    for who in ("host", "guest"):
        problems += differences(row.get(who), dict(leader=leader), f"[{who}] ")
    return problems


def catches_up(row):
    start, now, guest = (point(row.get(key), key) for key in ("start", "now", "guest"))
    problems = moved(now, start, 100)
    gap = math.dist(now, guest)
    if gap >= math.dist(start, guest):
        problems.append("no closer to the guest than before the walk")
    if gap > 300:
        problems.append(f"{gap:.2f} units from the guest, expected at most 300")
    return problems


def alias(aliases, slot):
    entries = [a for a in aliases if field(a, "id", int) == slot]
    if len(entries) != 1:
        raise Missing(f"expected one alias for slot {slot}, saw {len(entries)}")
    return field(entries[0], "ref", int)


def follow_target(row):
    if row.get("absent"):
        return ["follower absent on host"]
    expected = field(row, "expected", int)
    return differences(row, dict(follow_target=expected)) if expected else ["requested player absent"]


def same_cell(row):
    cell = field(row, "player_cell", int)
    if not cell:
        return ["player in transit"]
    if row.get("absent"):
        return ["follower missing from the host's cell"]
    return differences(row, dict(follower_cell=cell))


def returned(cell, before):
    if type(cell) is not int:
        raise Missing("missing arrival cell")
    return [] if cell and cell != before else [f"still outside in {cell:X}"]


def drift(at, spot):
    return math.dist(point(at, "guest position")[:2], point(spot, "arrival spot")[:2])


NUDGE = 50  # two actor radii: moved out of an overlapping landing, never thrown


def shoved(distances):
    return [f"[{game}] follower shoved the guest {gap:.1f} units off its spot, over {NUDGE}"
            for game, gap in distances.items() if number(gap, "guest drift") > NUDGE]


def landed(at, spot):
    gap = math.dist(point(at, "follower")[:2], point(spot, "arrival spot")[:2])
    return [] if gap < 40 else [f"copy {gap:.1f} from guest's arrival, expected under 40"]


def settled(row):
    return differences(row["rested"], dict(copy=True, npc=True, guest=True))
