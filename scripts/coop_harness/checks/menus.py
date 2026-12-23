"""Menu state, live simulation and the effects visible on each game."""
from . import Missing, compare_each, difference
from .dialogue import field, number, options, position, skill
from .inventory import integer, menu_state
from .travel import hours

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
    start, end = hours(before), hours(row)
    if end <= start:
        problems.append(f"host clock did not advance from {start:g} to {end:g}")
    return problems


def stamina(row, before):
    value = number(row.get("stamina"), "stamina")
    return [] if value > before + 5 else [f"stamina {before} -> {value}, need a gain over 5"]


def initial(row):
    number(row.get("stamina"), "stamina")
    hours(row)
    return []


def paused(state):
    if "flags" in state and state["flags"] is None:
        return ["offline journal closed"]

    def compare(key):
        value = field(state, key)
        if key == "flags":
            return [] if value & 1 else ["offline journal lost the pause flag"]
        return [] if value > 0 else [f"offline pause count is {value}"]

    return compare_each(("flags", "pauses"), compare)


def model(row, hidden=None):
    problems = difference("camera", field(row, "camera"), 0)
    value = field(row, "first_person_hidden", bool)
    if hidden is not None:
        problems += difference("first-person model hidden", value, hidden)
    return problems


def camera(state):
    integer(state, "camera")
    return []


def world_map(row):
    problems = difference("local map", field(row, "local_map", bool), False)
    problems += difference("world controls ready", field(row, "map_ready", bool), True)
    problems += menu_state(row.get("menus"), "MapMenu", True)
    problems += menu_state(row["menus"], "Cursor Menu", True)  # opens once the camera arrived (53119), and takes the mouse
    if extra := set(row["menus"]) - {"HUD Menu", "MapMenu", "Cursor Menu"}:
        problems.append(f"menus covering the world map {sorted(extra)}")
    return problems


def local_map(row):
    problems = difference("local map", field(row, "local_map", bool), True)
    problems += difference("local controls ready", field(row, "local_map_ready", bool), True)
    return problems + menu_state(row.get("menus"), "MapMenu", True)


def difficulty(row, host):
    integer(host, "host difficulty")
    return compare_each(("difficulty", "preference"), lambda key: difference(key, field(row, key), host))


def locks(rows, locked):
    wanted = dict(locked=locked)
    if locked:
        wanted.update(has_lock=True, lock_level=25)

    def compare(who):
        def compare_field(key):
            actual = field(rows[who], key, type(wanted[key]))
            return difference(f"{who} {key.replace('_', ' ')}", actual, wanted[key])

        return compare_each(wanted, compare_field)

    return compare_each(rows, compare)


def doors_shut(rows, closed):
    """Zero means a door without an open state. A player aims through an open door."""
    return [f"{who} door open state {field(door, 'open_state')}" for who, door in rows.items()
            if field(door, "open_state") not in (0, closed)]


def menu_stacks(row, menu, expected):
    def compare(who):
        try:
            return [f"{who} {p}" for p in menu_state(row.get(who), menu, expected[who])]
        except Missing as error:
            raise Missing(f"{who} {error}") from error

    return compare_each(expected, compare)


def journals(row):
    return menu_stacks(row, "Journal Menu", {"host": True, "guest": True})


def height(row, floor, rise, *, falling):
    z = position(row.get("position"))[2]
    if (z < floor + rise if falling else z > floor + rise):
        return []
    return [f"height {z:.1f}, expected {'below' if falling else 'above'} {floor + rise:.1f}"]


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
    def compare(who):
        now, prior = skill(row.get(who)), skill(before.get(who))
        if who == "other":
            return difference("other player's Speech", now, prior)
        return [] if now > prior else [f"trader Speech {prior} -> {now}, expected a gain"]

    return compare_each(("trader", "other"), compare)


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


def listed_stacks(row, item, expected):
    names = field(row, "entries", list)
    return difference(f"{item} listed stacks", sum(entry_matches(name, item) for name in names), expected)


def list_length(count):
    if number(count, "item list length") < 0 or int(count) != count:
        raise Missing(f"invalid item list length {count}")
    return int(count)


def entry_matches(text, wanted):
    if not isinstance(text, str):
        raise Missing(f"missing list entry for {wanted}")
    return text.lstrip("$").split(" (")[0].casefold() == wanted.lstrip("$").casefold()


def names_entry(names, wanted):
    return [] if any([entry_matches(name, wanted) for name in names]) else [f"{wanted} is absent ({names})"]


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
    return compare_each(("host", "guest"), lambda who: difference(f"{who} talking", field(row, who, bool), False))


def asks_how_many(alpha):
    """The quantity slider's alpha: it is always in the card, so no number means no reading."""
    if type(alpha) not in (int, float) or not 0 <= alpha <= 100:
        raise Missing(f"unreadable quantity prompt {alpha!r}")
    return alpha > 0


def purchase_step(row):
    """After one press on a priced item: the quantity prompt shows, or the purse paid (a single item)."""
    gold, before = number(row.get("gold"), "purse"), number(row.get("before"), "purse before")
    if gold < before:
        return []
    if asks_how_many(row.get("prompt")):
        return []
    return [f"no quantity prompt and the purse still holds {gold:g} (price {row.get('price')})"]


def stack_count(count):
    """An entry's count field (entryList.N.count, a number): its text is the bare name."""
    if not isinstance(count, (int, float)) or isinstance(count, bool) or count < 1 or int(count) != count:
        raise Missing(f"unreadable stack count {count!r}")
    return int(count)


def stacks_shown(row, item):
    """An open container's list shows one stack of `item` for each holder that has some, at that holder's count:
    `counts`, the count fields of the entries named `item`."""
    shown = sorted(stack_count(count) for count in field(row, "counts", list))
    held = sorted(n for n in (integer(count, f"{who} {item}") for who, count in field(row, "held", dict).items()) if n)
    return difference(f"{item} stacks listed", shown, held)
