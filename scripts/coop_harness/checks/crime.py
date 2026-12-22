"""What Skyrim charged, who saw it and how the witnesses reacted."""
import math
import re

from . import Missing, compare_each, difference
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


def both(rows, compare):
    return compare_each(("host", "guest"), lambda who: [f"{who} {p}" for p in compare(field(rows, who, dict))])


def hold_amounts(rows, faction, amounts):
    key = f"{faction:X}"

    def compare(row):
        actual = row.get(key, [0, 0])
        total({key: actual})
        return difference(f"{key} [violent, nonviolent]", list(actual), list(amounts))

    return both(rows, compare)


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
    return [f"charged {key} {amounts}" for key, amounts in rows.items() if any(amounts)]


def charged(reply, faction):
    return at_least(sum(bounties(reply).get(faction, (0, 0))), 1, f"{faction:X} bounty")


def flagged(reply, faction, wanted=True):
    return difference(f"{faction:X} enemy", faction in enemies(reply), wanted)


def flag_alone(reply, faction, wanted):
    """The party can be a hold's enemy without owing it anything."""
    return flagged(reply, faction, wanted) + difference(
        f"{faction:X} bounty", bounties(reply).get(faction, (0, 0)), (0, 0))


def detected(row, seen=True, at_least=1):
    level = field(row, "level")
    if seen:
        return [] if level >= at_least else [f"detection {level}, expected {at_least} or more"]
    return [] if level <= 0 else [f"detection {level}, expected <= 0"]


def unnoticed(row):
    """A witness that never looked has no detection level (39763)."""
    if not field(row, "known", bool) or "level" not in row:
        return []
    return detected(row, False)


def only_host_seen(row):
    """One witness's reading of both players at one moment: the host seen, the guest not."""
    return ([f"host: {p}" for p in detected(field(row, "host", dict), True)] +
            [f"guest: {p}" for p in unnoticed(field(row, "guest", dict))])


def chest_ready(row, shown):
    if problems := menu_state(row.get("menus"), "ContainerMenu", True):
        return problems
    if row.get("state") is None:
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
    expected = {"0": plain} if plain else {}
    if stolen:
        expected[f"{owner:X}"] = stolen
    return difference("guest sweetrolls by owner", amounts, expected)


def guest_rolls(row, plain, owner, stolen):
    def compare(key):
        if key == "stacks":
            return sweetrolls(row.get(key), plain, owner, stolen)
        return equals(row.get(key), plain + stolen, key)

    return compare_each(("bag", "record", "stacks"), compare)


def apart(places):
    gap = math.dist(point(places.get("host"), "host")[:2], point(places.get("guest"), "guest")[:2])
    return [] if gap > 70 else [f"only {gap:.1f} units apart in XY, need > 70"]


def witness_position(places):
    gap = math.dist(point(places.get("copy"), "host copy"), point(places.get("guest"), "guest"))
    return [] if gap < 60 else [f"copy {gap:.1f} units from the guest, need < 60"]


def nearest(row, wanted):
    """Horizontal distance from the NPC, so a step or a ledge does not decide who is nearer."""
    npc = point(row.get("npc"), "NPC")[:2]
    gaps = {who: math.dist(npc, point(row.get(who), who)[:2]) for who in ("host", "guest")}
    other = "host" if wanted == "guest" else "guest"
    return [] if gaps[wanted] < gaps[other] else [
        f"the {wanted} stands {gaps[wanted]:.0f} units away, the {other} {gaps[other]:.0f}"]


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


def fighting(row):
    if row.get("absent"):
        return ["the guard is absent from the host"]
    return at_least(row.get("combat_target"), 1, "combat target")


def spares(row, player):
    """Neither its fight nor its package goes for this player, who is alive."""
    def compare(key):
        if key == "dead":
            return equals(row.get(key), False, "spared player dead")
        return [f"the NPC's {key.replace('_', ' ')} is the spared player"] if field(row, key) == player else []

    return compare_each(("combat_target", "package_target", "dead"), compare)


def calm(row):
    """No named NPC fights anyone and nobody is charged."""
    def compare(part):
        if part == "bounty":
            return both(field(row, part, dict), uncharged)
        npcs = field(row, part, dict)
        if not npcs:
            raise Missing("no witnesses to watch")
        return compare_each(npcs, lambda npc: [f"{npc}: {p}" for p in target(npcs[npc], 0)])

    return compare_each(("targets", "bounty"), compare)


def pickpocketed(before, after, item, count):
    """The host's victim loses the items, and its copy on the guest, filled from it when the guest opened the menu
    (HostHolders sends a living NPC's contents only to a viewer), holds as many afterwards. The guest's bag and the
    host's record gain them."""
    def victim(who):
        was, now = field(before, who, dict), field(after, who, dict)
        lost = {}
        for base in was.keys() | now.keys():
            change = integer(was.get(base, 0), who) - integer(now.get(base, 0), who)
            if change:
                lost[f"{base:X}"] = change
        return difference(f"{who}: the victim lost", lost, {f"{item:X}": count} if count else {})

    def thief(where):
        return equals(after.get(where), integer(before.get(where), where) + count, where)

    def copy():
        owner = integer(field(after, "host", dict).get(item, 0), "host")
        return equals(integer(field(after, "guest", dict).get(item, 0), "guest"), owner, f"the copy's {item:X}, as its owner's")

    return compare_each(("host", "guest", "guest bag", "guest record"),
                        lambda key: victim(key) if key == "host" else copy() if key == "guest" else thief(key))


def guest_inventory(row):
    """Compare the whole guest character's inventory against the host's kept record; a row at 0 holds nothing."""
    record = {item: count for item, count in field(row, "record", dict).items() if count != 0}
    return difference("host record of guest items", record, field(row, "bag", dict))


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
    return [line for line in lines if re.fullmatch(r"[1-9][0-9]* bounty added to \S.*", line, re.IGNORECASE)]


def hud_line(lines, wanted=None):
    reports = bounty_lines(lines)
    if len(reports) != 1:
        return [f"expected one new bounty line in {lines}"]
    return [] if wanted is None else difference("guest HUD line", reports[0], wanted)


def bottles(row, inn_holders, wanted):
    parts = [row[holder] for holder in inn_holders]
    return counts({"guest": row["guest"], "inn": None if None in parts else sum(parts)}, wanted)
