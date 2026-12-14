"""Follower dialogue, native aliases, pathing and player positions."""
import math

from . import Missing, dialogue
from .inventory import menu_state, number, point
from .population import one, rendered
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


def agreed(rows, forms, slot, leader, target, *, waiting=False, dismissed=False):
    return not agreement(rows, forms, slot, leader, target, waiting=waiting, dismissed=dismissed)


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


def beside(actors, member, leader):
    follower = one(actors, "subject", member)
    player = one(actors, "subject", leader)
    return (rendered(follower, "local") and rendered(player, "copy")
            and math.dist(point(follower.get("position"), "follower"), point(player.get("position"), "leader")) < 350)


def idle(row, first=None):
    status = field(row, "status", dict)
    if not field(status, "ready", bool):
        return ["follower no longer ready"]
    problems = differences(status, dict(member=True, teammate=True, waiting=False))
    current = {key: field(status, key, int) for key in ("subject", "life", "leader", "restarts")}
    if first:
        problems += differences(current, {key: first["status"][key] for key in current})
    if not current["subject"] or not current["leader"] or not beside(row["actors"], current["subject"], current["leader"]):
        problems.append("live follower and guest copy not within 350 units")
    return problems


def alias(aliases, slot):
    entries = [a for a in aliases if field(a, "id", int) == slot]
    if len(entries) != 1:
        raise Missing(f"expected one alias for slot {slot}, saw {len(entries)}")
    return field(entries[0], "ref", int)


def dismissed(value, npc):
    if type(value) is not int:
        raise Missing("no follower slot reading")
    return [f"slot still holds {npc:X}"] if value == npc else []


def follow_target(row):
    if row.get("absent"):
        return ["follower absent on host"]
    expected = field(row, "expected", int)
    return differences(row, dict(follow_target=expected)) if expected else ["requested player absent"]


def advanced(row):
    problems = differences(row, dict(online=True))
    if not field(row, "world", int):
        problems.append("guest has no active world before reload")
    hour = field(row, "hour", int, float)
    if hour <= 16:
        problems.append(f"guest hour {hour}, expected past 16")
    return problems


def restored(row, before, npc):
    host, guest = field(row, "host", dict), field(row, "guest", dict)
    problems = differences(guest, dict(online=True), "guest ")
    world = field(host, "world", int)
    if not world or world == before:
        problems.append(f"host has not replaced world {before}")
    problems += differences(guest, dict(world=world), "guest ")
    for who, game in (("host", host), ("guest", guest)):
        problems += [f"[{who}] {p}" for p in dialogue.input_problems(game)]
        if not field(game, "others", list):
            problems.append(f"[{who}] no visible player copy")
    if field(guest, "hour", int, float) >= 13:
        problems.append(f"guest hour {guest['hour']}, expected before 13")
    problems += differences(row, dict(slot=npc, wait=0.0))
    return problems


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


def shoved(distances):
    return [f"[{game}] follower shoved the guest {gap:.1f} units off its spot"
            for game, gap in distances.items() if number(gap, "guest drift") > 10]


def landed(at, spot):
    gap = math.dist(point(at, "follower")[:2], point(spot, "arrival spot")[:2])
    return [] if gap < 40 else [f"copy {gap:.1f} from guest's arrival, expected under 40"]


def settled(row):
    return differences(row["rested"], dict(copy=True, npc=True, guest=True))
