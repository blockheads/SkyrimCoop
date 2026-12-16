"""Scripted objects and party property, checked on their observed references."""
from . import Missing, compare_each, crime, rides
from .combat import ids
from .inventory import counts, equals, integer, number, point
from .session import field


def stone(row, inserted):
    return (equals(row.get("sword"), inserted, "sword enabled")
            + equals(row.get("box"), not inserted, "box enabled"))


def sword_hands(row, copy, staff, before=None):
    form = integer(row.get("form"), "guest copy")
    if form != copy:
        return [f"host shows guest copy {form:X}, expected {copy:X}"]
    owner = ids(row.get("owner"), "guest hands", 2)
    shown = ids(row.get("copy"), "copy hands", 2)
    if staff in owner or staff in shown:
        return [f"staff {staff:X} in hand: guest {owner}, copy {copy:X} {shown}"]
    expected = owner if before is None else before
    return equals(owner, expected, "guest hands") + equals(shown, expected, f"copy {copy:X} hands")


def stayed_unequipped(events, copy, staff):
    gap = None
    for event in events:
        if event["kind"] != "equip":
            continue
        if type(event.get("actor")) is not int or type(event.get("item")) is not int:
            gap = f"unreadable host equip event {event}"
        elif event["actor"] == copy and event["item"] == staff:
            return [f"host event {event['seq']}: guest copy {copy:X} equipped staff {staff:X}"]
    if gap:
        raise Missing(gap)
    return []


def statue_hits(targets, copy):
    problems = [] if copy in targets else [f"no statue hit on guest copy {copy:X}, hit {targets}"]
    if 0x14 in targets:
        problems.append("statue hit the host player")
    return problems


def guest_trigger(state):
    if not isinstance(state, str):
        raise Missing("guest trigger state unavailable")
    return ["guest trigger started polling"] if state == "polling" else []


def burns(effects, wanted):
    for event in effects:
        if integer(event.get("target"), "effect target") == 0x14 and integer(event.get("effect"), "effect") == wanted:
            return []
    return [f"no effect {wanted:X} on guest player"]


def ring_start(state):
    if not isinstance(state, str):
        raise Missing("ring state unavailable")
    if not state.startswith("position") or state[-1] not in "123":
        return [f"unexpected starting position {state!r}"]
    return []


def turned(state):
    return f"position0{int(state[-1]) % 3 + 1}"


def ring_pose(row, compare, compare_pose):
    for game in ("host", "guest"):
        ref = row.get(game)
        if not isinstance(ref, dict) or not isinstance(ref.get("pose"), dict) or not ref["pose"]:
            raise Missing(f"{game} ring pose unavailable")
        for name, node in ref["pose"].items():
            label = f"{game} ring node {name}"
            if not isinstance(node, dict) or not isinstance(node.get("rotate"), list) or len(node["rotate"]) != 9:
                raise Missing(f"{label} rotation unavailable")
            point(node.get("position"), label)
            for value in node["rotate"]:
                number(value, label)
    host, guest = row["host"], row["guest"]
    differences = compare(host, guest)
    # The world comparison skips an untouched model without a graph. Here its pose matters too.
    if not any(ref.get(key) for ref in (host, guest) for key in ("changes", "graph")):
        if issue := compare_pose(host["pose"], guest["pose"]):
            differences["pose"] = issue
    return [f"{key}: {detail}" for key, detail in differences.items()]


def starting_door(row, closed):
    return counts(row, dict(host=closed, guest=closed, swords=0))


def no_new_bounty(row):
    """Every game keeps the party's bounty as it was."""
    before, after = row["before"], row["after"]
    return compare_each(rides.SCREENS, lambda who: [
        f"[{who}] {change}" for change in crime.changes(field(before, who, dict), field(after, who, dict))])


def for_sale(owner, party):
    return ["already the party's"] if integer(owner, "owner before the purchase") == party else []


def rental_line(info, no_gold):
    if not integer(info, "rental line"):
        return ["rent a room has no dialogue line"]
    return [f"offered the no-gold line {info:X} with money available"] if info == no_gold else []


def jarl(lines):
    if not isinstance(lines, list) or not all(isinstance(line, str) for line in lines):
        raise Missing("missing HousePurchase quest variables")
    if not any("'WhiterunJarl'->" in line and "NONE" not in line for line in lines):
        return ["WhiterunJarl alias unfilled"]
    return []


def seated(row):
    problems = equals(row.get("has_3d"), True, "Proventus has 3D")
    if not integer(row.get("furniture"), "Proventus furniture"):
        problems.append("Proventus is still on his way to the chair")
    return problems


def furnishings(row):
    problems = []
    if not row.get("beds"):
        problems.append("no enabled bed")
    if not row.get("chests"):
        problems.append("no container with items")
    return problems


def horse_names(row):
    for who in ("host", "guest"):
        if not isinstance(row.get(who), str):
            raise Missing(f"{who} horse name unreadable")
    problems = equals(row["guest"], row["host"], "guest horse name")
    if row["host"] in ("Horse", ""):
        problems.append(f"host horse still unnamed ({row['host']!r})")
    return problems


def partys_horse(rows, owner):
    return compare_each(rides.SCREENS, lambda who: [f"[{who}] {p}" for p in rides.party_horse(rows[who], owner)])
