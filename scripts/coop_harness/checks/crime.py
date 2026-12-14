"""What Skyrim charged, who saw it and how the witnesses reacted."""
import math

from . import Missing
from .barter import difference
from .chest import lists
from .dialogue import field
from .inventory import counts, equals, menu_state, number, point
from .story import integer


def eye(reply):
    level = field(reply, "level")
    seeing = integer(field(reply, "seeing"), "seeing")
    stealth = number(reply.get("stealth"), "stealth")
    fighting = field(reply, "in_combat", bool)
    # 40593 uses remaining stealth points in combat and the detection threshold otherwise.
    shows = max(0, 100 - int(stealth)) if fighting else (100 if level > 0 else 0)
    return dict(level=level, seeing=seeing, stealth=stealth, in_combat=fighting, shows=shows)


def bounties(reply):
    """CrimeReads::Bounty can return an empty array or a zero row for a scripted enemy."""
    rows = {}
    for hold in field(reply, "bounty", list):
        faction = integer(field(hold, "faction"), "crime faction", 1)
        if faction in rows:
            raise Missing(f"duplicate bounty for {faction:X}")
        rows[faction] = (integer(hold.get("violent"), f"{faction:X} violent"),
                         integer(hold.get("nonviolent"), f"{faction:X} nonviolent"))
    return rows


def enemies(reply):
    flags = {integer(field(hold, "faction"), "crime faction", 1): field(hold, "enemy", bool)
             for hold in field(reply, "bounty", list)}
    if len(flags) != len(reply["bounty"]):
        raise Missing("duplicate crime faction")
    return {key for key, enemy in flags.items() if enemy}


def ledger(reply):
    return {f"{faction:X}": list(amounts) for faction, amounts in bounties(reply).items()}


def total(rows):
    if not isinstance(rows, dict):
        raise Missing("unreadable bounty")
    result = 0
    for faction, amounts in rows.items():
        if not isinstance(amounts, (list, tuple)) or len(amounts) != 2:
            raise Missing(f"invalid bounty for {faction}: {amounts}")
        result += sum(integer(n, f"{faction} bounty") for n in amounts)
    return result


def at_least(count, minimum, label):
    return [] if integer(count, label) >= minimum else [f"{label} {count}, expected at least {minimum}"]


def party_minimum(rows, minimum):
    return [p for who in ("host", "guest")
            for p in at_least(total(field(rows, who, dict)), minimum, f"{who} bounty")]


def hold_amounts(rows, faction, amounts):
    key = f"{faction:X}"
    problems = []
    for who in ("host", "guest"):
        actual = field(rows, who, dict).get(key, [0, 0])
        total({key: actual})
        problems += difference(f"{who} {key} [violent, nonviolent]", list(actual), list(amounts))
    return problems


def changes(before, after):
    return [f"{key} [violent, nonviolent] {before.get(key)} -> {after.get(key)}"
            for key in sorted(before.keys() | after.keys()) if before.get(key) != after.get(key)]


def agreed(rows):
    host, guest = field(rows, "host", dict), field(rows, "guest", dict)
    total(guest)
    # Two empty ledgers after a positive charge are not evidence it reached the guest.
    return at_least(total(host), 1, "host bounty") + [
        f"host -> guest {p}" for p in changes(host, guest)]


def one_fine(rows):
    total(rows)
    charged = [key for key, amounts in rows.items() if sum(amounts)]
    return [] if len(charged) == 1 else [f"expected one charged faction, got {charged}"]


def uncharged(rows):
    total(rows)
    return [f"unseen theft charged {key} {amounts}" for key, amounts in rows.items() if any(amounts)]


def flagged(reply, faction, wanted=True):
    return difference(f"{faction:X} enemy", faction in enemies(reply), wanted)


def pardon(reply, faction, wanted):
    return flagged(reply, faction, wanted) + difference(
        f"{faction:X} bounty", bounties(reply).get(faction, (0, 0)), (0, 0))


def charged(reply, faction, *, hostile=False):
    amount = sum(bounties(reply).get(faction, (0, 0)))
    problems = at_least(amount, 1, f"{faction:X} bounty")
    return problems + (flagged(reply, faction) if hostile else [])


def detected(row, seen=True):
    level = field(row, "level")
    return [] if (level > 0) == seen else [f"detection {level}, expected {'> 0' if seen else '<= 0'}"]


def chest_ready(row, shown):
    if row.get("state") is None:
        if problems := menu_state(row.get("menus"), "ContainerMenu", True):
            return problems
        raise Missing("open ContainerMenu has no inventory list reading")
    return lists(row["state"], shown)


def sweetrolls(stacks, plain, owner, stolen):
    """ExtraOwnership belongs to the guest's individual stacks, which Skyrim may split."""
    if not isinstance(stacks, list):
        raise Missing("guest sweetroll stacks unavailable")
    amounts = {}
    for stack in stacks:
        key = f"{integer(field(stack, 'owner'), 'sweetroll owner'):X}"
        amounts[key] = amounts.get(key, 0) + integer(field(stack, "count"), "stack count", 1)
    expected = {"0": plain}
    if stolen:
        expected[f"{owner:X}"] = stolen
    return difference("guest sweetrolls by owner", amounts, expected)


def apart(places):
    gap = math.dist(point(places.get("host"), "host")[:2], point(places.get("guest"), "guest")[:2])
    return [] if gap > 70 else [f"only {gap:.1f} units apart in XY, need > 70"]


def witness_position(places):
    gap = math.dist(point(places.get("copy"), "host copy"), point(places.get("guest"), "guest"))
    return [] if gap < 60 else [f"copy {gap:.1f} units from the guest, need < 60"]


def trespass(row, wanted):
    return counts(row, {"flag": wanted, "trespass": wanted})


def enemy(row):
    return counts(row, {"reaction": 1, "hostile": True})


def target(row, wanted, *, package=False):
    if row.get("absent"):
        return ["the actor is absent from the host"]
    combat = field(row, "combat_target")
    if not package:
        return difference("combat target", combat, wanted)
    other = field(row, "package_target")
    if wanted in (combat, other):
        return []
    return [f"combat target {combat}, package target {other} (package {row.get('running_package')}), expected {wanted}"]


def given_back(row):
    return equals(row.get("carried"), 0, "thief carries") + at_least(row.get("held"), 1, "owner holds")


def new_lines(reply, mark):
    shown = integer(field(reply, "shown"), "HUD count")
    lines = field(reply, "messages", list)
    if any(not isinstance(line, str) for line in lines) or len(lines) > shown:
        raise Missing("invalid HUD history")
    count = shown - integer(mark, "HUD mark")
    if count < 0 or count > len(lines):
        raise Missing(f"HUD history lost since {mark}: {shown} shown, {len(lines)} retained")
    return lines[len(lines) - count:]


def bounty_lines(lines):
    return [line for line in lines if line.split(" ", 1)[0].isdigit()]


def hud_line(lines, wanted=None):
    if wanted is None:
        return [] if bounty_lines(lines) else [f"no new bounty line in {lines}"]
    return [] if wanted in lines else [f"guest HUD lines {lines}, expected {wanted!r}"]
