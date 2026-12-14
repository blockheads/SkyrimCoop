"""Menu state, live simulation and the effects visible on each game."""
from . import Missing, compare_each
from .barter import difference
from .dialogue import field, number, options, position, skill
from .inventory import menu_state

PAUSE_FLAGS = 0x1000021


def running(state):
    """Null flags mean closed. A measured pause still counts if the other field is unreadable."""
    problems = []
    flags, pauses = state.get("flags"), state.get("pauses")
    if "flags" in state and flags is None:
        problems.append("menu closed before its simulation check")
    elif type(flags) is int and flags & PAUSE_FLAGS:
        problems.append(f"menu still pauses (flags {flags:#x})")
    if type(pauses) is int and pauses:
        problems.append(f"game still pauses (pause count {pauses})")
    if not problems:
        field(state, "flags")
        field(state, "pauses")
    return problems


def simulation(row, before):
    problems = running(row) + stamina(row, before["stamina"])
    hour = number(row.get("hour"), "host hour")
    if hour == before["hour"]:
        problems.append(f"host clock still at {hour}")
    return problems


def stamina(row, before):
    value = number(row.get("stamina"), "stamina")
    return [] if value > before + 5 else [f"stamina {before} -> {value}, need a gain over 5"]


def initial(row):
    number(row.get("stamina"), "stamina")
    number(row.get("hour"), "host hour")
    return []


def paused(state):
    if "flags" in state and state["flags"] is None:
        return ["offline journal closed"]
    problems = [] if field(state, "flags") & 1 else ["offline journal lost the pause flag"]
    return problems + ([] if field(state, "pauses") else ["offline pause count is zero"])


def model(row, hidden=None):
    problems = difference("camera", field(row, "camera"), 0)
    value = field(row, "first_person_hidden", bool)
    if hidden is not None:
        problems += difference("first-person model hidden", value, hidden)
    return problems


def world_map(row):
    problems = difference("local map", field(row, "local_map", bool), False)
    if "takes_input" in row:
        return problems + difference("world map ready and unobstructed", field(row, "takes_input", bool), True)
    problems += difference("world controls ready", field(row, "map_ready", bool), True)
    problems += menu_state(row.get("menus"), "MapMenu", True)
    if extra := set(row["menus"]) - {"HUD Menu", "MapMenu", "Cursor Menu"}:
        problems.append(f"menus covering the world map {sorted(extra)}")
    return problems


def difficulty(row, host):
    return [p for key in ("difficulty", "preference") for p in difference(key, field(row, key), host)]


def locks(rows, locked):
    problems = []
    for who, door in rows.items():
        problems += difference(f"{who} locked", field(door, "locked", bool), locked)
        if locked:
            problems += difference(f"{who} has lock", field(door, "has_lock", bool), True)
            problems += difference(f"{who} lock level", field(door, "lock_level"), 25)
    return problems


def chest_lid(row, closed, compare, compare_pose):
    """A closed flag alone cannot show a lid left partway through its animation."""
    def visible_chest(who):
        ref = field(row, who, dict)
        if ref.get("absent"):
            return [f"{who} chest absent after enable"]
        if not field(ref, "has_3d", bool) or field(ref, "hidden", bool):
            return [f"{who} chest has no visible model after enable"]
        if field(ref, "open_state") != closed:
            return [f"{who} chest open state {ref['open_state']}, expected closed ({closed})"]
        pose = ref.get("pose")
        if not isinstance(pose, dict) or not pose:
            raise Missing(f"{who} chest pose unavailable")
        for name, node in pose.items():
            position(field(node, "position", list))
            rotation = field(node, "rotate", list)
            if len(rotation) != 9:
                raise Missing(f"{who} chest node {name} needs a 3x3 rotation")
            for value in rotation:
                number(value, f"{who} chest node {name} rotation")
        return []

    if problems := compare_each(("host", "guest"), visible_chest):
        return problems
    host, guest = row["host"], row["guest"]
    differences = compare(host, guest)
    # The general world comparison can skip poses on unchanged references.
    if "pose" not in differences and (moved := compare_pose(host["pose"], guest["pose"])):
        differences["pose"] = moved
    return [f"{key}: {detail}" for key, detail in differences.items()]


def menu_stacks(row, menu, expected):
    problems, gaps = [], []
    for who, opened in expected.items():
        try:
            problems += [f"{who} {p}" for p in menu_state(row.get(who), menu, opened)]
        except Missing as error:
            gaps.append(f"{who} {error}")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def journals(row):
    return menu_stacks(row, "Journal Menu", {"host": True, "guest": True})


def height(row, floor, rise, *, falling):
    z = position(row.get("position"))[2]
    if (z < floor + rise if falling else z > floor + rise):
        return []
    return [f"height {z:.1f}, expected {'below' if falling else 'above'} {floor + rise:.1f}"]


def saves(row, guest):
    before, after = field(row, "before", dict), field(row, "after", dict)
    changed = sorted(name for name in after.keys() | before.keys() if before.get(name) != after.get(name))
    if guest:
        return [f"guest journal changed {name}" for name in changed]
    saved = field(row, "saved", str)
    return [] if saved in changed and saved in after else [f"host save {saved} unchanged or missing"]


def merchant_offer(row):
    if not any("sale" in o["text"].lower() for o in options(row)):
        return ["no sale option in merchant dialogue"]
    return []


def merchant_menus(row):
    stacks = {"trader": row.get("trader"), "other player": row.get("other")}
    return menu_stacks(stacks, "BarterMenu", {"trader": True, "other player": False})


def price(value):
    return [] if number(value, "price") > 0 else [f"no positive price ({value})"]


def purchase(row, before):
    trader, other = skill(row.get("trader")), skill(row.get("other"))
    prior = skill(before["trader"])
    problems = [] if trader > prior else [f"trader Speech {prior} -> {trader}, expected a gain"]
    return problems + difference("other player's Speech", other, skill(before["other"]))


def scenes(row):
    """The owner and every guest form must each have an actual gameplay scene reading."""
    host = scene(field(row, "owner", dict))
    guest = field(row, "guest", dict)
    forms = {field(row, "original", str), field(row, "copy", str)}
    problems, gaps = [], []
    for form in sorted(forms):
        try:
            current = scene(guest.get(form))
        except Missing as error:
            gaps.append(f"guest {form} scene unavailable ({error})")
            continue
        if current != host:
            problems.append(f"guest {form} scene {current:X}, host {host:X}")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def list_entry(row, item, present):
    names = field(row, "entries", list)
    if any(type(name) is not str for name in names):
        raise Missing(f"unreadable entry in {names}")
    return difference(f"{item} listed", any(item in name for name in names), present)


def list_length(count):
    if number(count, "item list length") < 0 or int(count) != count:
        raise Missing(f"invalid item list length {count}")
    return int(count)


def entry_matches(text, wanted):
    if not isinstance(text, str):
        raise Missing(f"missing list entry for {wanted}")
    return text.lstrip("$").split(" (")[0].casefold() == wanted.lstrip("$").casefold()


def highlight_moved(value, previous):
    return [] if number(value, "highlight") != previous else [f"highlight stayed on {previous}"]


def scene(actor):
    # ReadAttention returns an empty record when there is no current process.
    if field(actor, "process") < 0:
        raise Missing("merchant has no process")
    value = field(actor, "scene")
    if value < 0:
        raise Missing(f"invalid scene form {value}")
    return value


def goodbye(row):
    return [p for who in ("host", "guest") for p in difference(f"{who} talking", field(row, who, bool), False)]


def quantity(value):
    if type(value) not in (bool, int, float) or value not in (0, 1):
        raise Missing(f"unreadable quantity prompt {value!r}")
    return []
