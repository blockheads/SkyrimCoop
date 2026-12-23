"""Native NPC, AI and animation job observations."""
import math

from . import Missing, compare_each
from .inventory import integer, point
from .session import differences, field


def absent(row):
    return [f"copy {row['form']:08X} is absent"] if row.get("present") is False else []


def guest_copy(world):
    """The copy and its fields have to come from the same host snapshot."""
    field(world, "20", dict)
    copies = [(form, row) for form, row in world.items() if form != "20" and field(row, "player", bool)]
    if not copies:
        return 0, {}
    if len(copies) != 1:
        raise Missing(f"ambiguous guest copies {[key for key, _ in copies]}")
    form, row = copies[0]
    if not isinstance(form, str) or not form.isdecimal():
        raise Missing(f"invalid guest copy form {form!r}")
    return int(form), row


def loaded_copy(matches):
    if not matches:
        return ["no copy with this session id"]
    problems = [] if len(matches) == 1 else [f"multiple copies: {list(matches)}"]
    for form, loaded in matches.items():
        if type(loaded) is not bool:
            raise Missing(f"{form} missing has_3d")
        if not loaded:
            problems.append(f"{int(form):X} has no model")
    return problems


def assigned(session_id):
    return [] if integer(session_id, "session id") >= 0 else ["NPC still unassigned"]


def staged(position, goal, *, copy=False, vertical=False):
    position, goal = point(position, "NPC position"), point(goal, "stage")
    distance = math.dist(position[:2], goal[:2])
    limit = 60 if copy else 40
    problems = [] if distance < limit else [f"{distance:.1f} from stage, expected under {limit}"]
    if vertical and abs(position[2] - goal[2]) >= 60:
        problems.append(f"height {position[2]}, wanted within 60 of {goal[2]}")
    return problems


def staged_copy(row, session_id, goal):
    if row.get("absent"):
        return ["copy missing from the stage"]
    return differences(row, dict(session_id=session_id)) + staged(row.get("position"), goal, copy=True)


def retired(guest):
    # Retire drops the binding. A hidden placed reference can stay enabled.
    return differences(guest, dict(copy=False, has_3d=False), "guest ")


def follows_home(row):
    host, guest = field(row, "host", dict), field(row, "guest", dict)
    if not host:
        return ["host reference absent"]
    if not guest:  # actor_place confirmed "no such actor"
        return []
    if guest.get("deleted") is True:
        return differences(guest, dict(has_3d=False), "deleted guest reference ")
    if not field(guest, "copy", bool) or not field(guest, "has_3d", bool) or not field(host, "has_3d", bool):
        return retired(guest)
    problems = differences(guest, dict(cell=field(host, "cell", int), disabled=field(host, "disabled", bool)), "guest ")
    gap = math.dist(point(host.get("position"), "host"), point(guest.get("position"), "guest"))
    if gap >= 64:
        problems.append(f"guest {gap:.1f} from host, expected under 64")
    return problems


def taken_away(rows):
    return compare_each(rows, lambda who: differences(rows[who], dict(disabled=True, has_3d=False), f"{who} "))


def shown_again(rows):
    return compare_each(rows, lambda who: differences(rows[who], dict(disabled=False, has_3d=True, copy=who == "guest"), f"{who} "))


def faded(rows):
    return differences(rows, {"host": 0, "guest": 0}, "fade state ")


def fortified(pool):
    value = field(pool, "temporary", int, float)
    return [] if value > 0.5 else [f"temporary magicka {value}, expected over 0.5"]


def magicka(rows):
    problems = fortified(rows.get("host"))
    for key in ("permanent", "temporary"):
        owner = field(rows.get("host"), key, int, float)
        copy = field(rows.get("guest"), key, int, float)
        if abs(owner - copy) > 0.5:
            problems.append(f"{key} magicka: owner {owner}, copy {copy}")
    return problems


def retained_readers(row):
    """Each reader held before the deletion still queues its load, with its own lock and callback (E16)."""
    held = {load["reader"]: load for load in copy_reader_loads(row["after"], row["copy"]) if "reader" in load}
    problems = []
    for reader in row["before"]:
        load = held.get(reader)
        if load is None:
            problems.append(f"copy lost its queued turn reader {reader} on deletion")
        elif load.get("owner_gone") is not False or load.get("callback_held") is not True:
            problems.append(f"turn reader {reader} lost its lock or callback on deletion: {load}")
    return problems


def stack_extra(stacks, extra, beside=None):
    if not isinstance(stacks, list) or any(not isinstance(types, list) or any(type(t) is not int for t in types)
                                          for types in stacks):
        raise Missing("stack_extras did not return a list of types for every stack")
    problems = [] if any(extra in types for types in stacks) else [f"no stack has extra {extra}"]
    if beside is not None and not any(extra not in types and sorted(types) == sorted(beside) for types in stacks):
        problems.append(f"no separate stack has exactly {beside} without extra {extra}")
    return problems


def stacks_exactly(stacks, *wanted):
    """Each wanted set of extra types is one stack's, exactly (worn [142, 22, 61] beside its twin [142])."""
    if not isinstance(stacks, list) or any(not isinstance(types, list) or any(type(t) is not int for t in types)
                                          for types in stacks):
        raise Missing("stack_extras did not return a list of types for every stack")
    held = sorted(sorted(types) for types in stacks)
    return [f"no stack has exactly {sorted(w)} (stacks {held})" for w in wanted if sorted(w) not in held]


def heap_history(heap):
    if not field(heap, "recording", bool):
        raise Missing("heap history is off: call count_double_frees first")
    count = field(heap, "double_frees", int)
    return [] if count == 0 else [f"{count} engine block(s) freed twice (see DOUBLE FREE lines)"]


def live_loads(loads, kind):
    if not isinstance(loads, list):
        raise Missing("no clip queue")
    return [load for load in loads if field(load, "live", bool) and field(load, "kind", int) == kind]


# A copy's turn is read by our held reader into an action set (3) or a movement idle's (47).
TURN_KINDS = (3, 47)


def copy_reader_loads(loads, copy):
    """The live loads our readers queued for that copy; the copy's own process loads carry no copy field."""
    return [load for kind in TURN_KINDS for load in live_loads(loads, kind) if load.get("copy") == copy]


def turn_readers(loads, copy):
    return sorted({field(load, "reader", int) for load in copy_reader_loads(loads, copy)
                   if load.get("owner_gone") is False and load.get("callback_held") is True})


def turn_finished(loads, copy):
    """Losing the reader or callback while queued does not mean the load finished."""
    return [f"still queued: {load}" for load in copy_reader_loads(loads, copy)]


def live_locks(loads):
    problems, unknown = [], []
    for load in loads:
        if not field(load, "live", bool):
            continue
        if load.get("owner_gone") is True:
            problems.append(f"released lock: set {load['kind']} of {load.get('copy') or load['owner']:X} ({load['stage']})")
        elif load.get("owner_gone") is not False:
            unknown.append(f"could not identify owner of set {load.get('kind')}")
    if unknown and not problems:
        raise Missing(" | ".join(unknown))
    return problems + unknown


def instant_callbacks(row):
    problems, unknown = [], []
    for load in row["loads"]:
        if load.get("callback_held") is False:
            problems.append(f"{load.get('copy') or load.get('owner')} lost a queued instant callback")
        elif load.get("callback_held") is not True:
            unknown.append("could not identify a queued instant callback's owner")
    if lost := set(row["previous"]) - set(row["readers"]):
        problems.append(f"queued instant readers {sorted(lost)} disappeared while held")
    if unknown and not problems:
        raise Missing(" | ".join(unknown))
    return problems + unknown


def names_wrong(names, *, panels=("host", "guest")):
    wrong = []
    for label, other in (("host", "guest"), ("guest", "host")):
        character = field(names.get(other), "character", str)
        if not character:
            wrong.append(f"the {other}'s character has no name")
        seen = names[label]
        if field(seen, "other_copy", str).lower() != character.lower():
            wrong.append(f"the {other}'s copy on the {label} shows {seen['other_copy']!r}, its character is {character!r}")
        if field(seen, "roster", list) != [character]:
            wrong.append(f"the {label}'s roster lists {seen['roster']}, the {other}'s character is {character!r}")
        if (field(seen, "party_panel", list) or label in panels) and seen["party_panel"] != [character]:
            wrong.append(f"the {label}'s party panel shows {seen['party_panel']}, the {other}'s character is {character!r}")
    for npc, (owner, copy) in field(names, "npcs", dict).items():
        if not isinstance(owner, str) or not isinstance(copy, str):
            raise Missing(f"missing name for NPC {npc}")
        if owner.lower() != copy.lower():
            wrong.append(f"NPC {npc} is {owner!r} on the host, {copy!r} on the guest")
    return wrong


def positioned(position):
    point(position, "position")
    return []


def has_identity(identity):
    if not isinstance(identity, dict):
        raise Missing("no identity reading")
    return [] if identity else ["guard has no identity yet"]
