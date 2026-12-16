"""Whose an item is: the party's, a player's own, or the merchant's it was sold to."""
from . import Missing, compare_each, difference
from .inventory import balances, counts, has_ref, integer, number, raw_count
from .menus import price

PLAYERS = ("host", "guest")
MARK = "[Q] "


def held(row, *, host, guest):
    """Each bag on its owner's game, and the host's record of the guest's."""
    return counts(row, dict(host=host, guest=guest, record=guest))


def one_loose_item(refs):
    return has_ref(refs) or difference("loose items", len(refs), 1)


def stack_names(stacks):
    """The custom name of every copy. An ordinary item has none."""
    if not isinstance(stacks, list):
        raise Missing("unreadable item stacks")
    names = []
    for stack in stacks:
        if not isinstance(stack, dict) or not isinstance(stack.get("name"), str):
            raise Missing(f"unreadable stack {stack!r}")
        count = integer(stack.get("count"), "stack count")
        if count <= 0:
            raise Missing(f"invalid stack count {count}")
        names.extend([stack["name"]] * count)
    return names


def party_item(row, name):
    """Every player carries exactly one, and can tell it from its own items."""
    def part(who):
        if who == "counts":
            return held(row["counts"], host=1, guest=1)
        return difference(f"{who} stacks", stack_names(row["stacks"].get(who)), [MARK + name])

    return compare_each(("counts", *PLAYERS), part)


def unmarked(stacks):
    return compare_each(PLAYERS, lambda who: [f"{who} carries {name!r} as the party's"
                                              for name in stack_names(stacks.get(who)) if name.startswith(MARK)])


def readable(row):
    return [p for who in (*PLAYERS, "record") for p in raw_count(row.get(who), who)]


def one_more_each(row, before):
    return counts(row, {who: integer(before.get(who), f"{who} before") + 1 for who in (*PLAYERS, "record")})


def quest_count(row, *, host, guest):
    """The quest counts both bags together."""
    def part(what):
        if what == "bags":
            return held(row, host=host, guest=guest)
        return difference("quest count", number(row.get("global"), "quest count"), host + guest)

    return compare_each(("bags", "quest"), part)


def dressed(stacks, pieces):
    def missing(who):
        worn = set()
        stack_names(stacks.get(who))
        for stack in stacks[who]:
            if type(stack.get("worn")) is not bool:
                raise Missing(f"{who} worn state unreadable")
            if stack["worn"]:
                worn.add(stack["item"])
        return [f"{who} does not wear {piece:X}" for piece in pieces if piece not in worn]

    return compare_each(PLAYERS, missing)


def drop_quest(row, dropped):
    for quest, aliases in row.items():
        if not isinstance(aliases, list):
            raise Missing(f"{quest} aliases unreadable")
        if [dropped, "Item"] in aliases:
            return int(quest)
    return None


def holds_drop(row, dropped):
    return [] if drop_quest(row, dropped) else [f"no Item alias holds {dropped:X}"]


def category_index(names, category):
    """The shop lists the merchant and then the player above each one's categories."""
    if not isinstance(names, list) or not all(isinstance(n, str) for n in names):
        raise Missing(f"unreadable categories {names!r}")
    owner, section = category
    if not owner:
        raise Missing("missing trader name")
    try:
        return names.index(section, names.index(owner))
    except ValueError:
        return None


def category_shown(names, category):
    return [] if category_index(names, category) is not None else [f"missing {category} in {names}"]


def card(row, wanted):
    name = row.get("card")
    if not isinstance(name, str):
        raise Missing("item card name unavailable")
    problems = [] if wanted in name else [f"card shows {name!r}, expected {wanted}"]
    return problems + price(row.get("price"))


def funded(row, least):
    return balances(row) + [f"{who} has {row[who]} gold, needs {least}" for who in PLAYERS if row[who] < least]


def purse_change(row, before, *, host, guest):
    return held(row, host=integer(before.get("host"), "host purse before") + host,
                guest=integer(before.get("guest"), "guest purse before") + guest)
