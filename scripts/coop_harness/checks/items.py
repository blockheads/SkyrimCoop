"""Replay quest bindings, per-holder counts, shop choices and bystander transfers."""
from . import Missing, compare_each
from .inventory import balances, counts, equals, gained, integer, number
from .menus import price

HOLDERS = ("host player", "host copy", "client player", "client copy")


def everyone(count):
    return dict.fromkeys(HOLDERS, count)


def keepers(finder, count):
    others = ("client player", "host copy") if not finder else ("host player", "client copy")
    return {**everyone(1), **dict.fromkeys(others, count)}


def stack_count(stacks, match):
    if not isinstance(stacks, list):
        raise Missing("unreadable item stacks")
    total = 0
    for stack in stacks:
        if not isinstance(stack, dict) or not isinstance(stack.get("name"), str):
            raise Missing(f"unreadable stack {stack!r}")
        count = integer(stack.get("count"), "stack count")
        if match(stack):
            total += count
    return total


def named_stacks(row, match):
    return {who: stack_count(stacks, match) for who, stacks in row.items()}


def no_tags(tagged):
    return [f"{who} carries {n} tagged, expected plain" for who, n in tagged.items() if n]


def reward(row, before):
    return counts(row, {who: integer(before.get(who), who) + 1 for who in HOLDERS})


def journal(row):
    def held(game):
        bag = row.get(game)
        if not isinstance(bag, dict):
            raise Missing(f"{game} journal unreadable")
        problems = equals(bag.get("count"), 1, f"{game} journal count")
        stacks = bag.get("stacks")
        stack_count(stacks, lambda s: True)
        names = [[s["count"], s["name"]] for s in stacks]
        return problems + equals(names, [[1, "[Q] Arvel's Journal"]], f"{game} journal stacks")

    return compare_each(("host", "guest"), held)


def running(flags):
    return [] if integer(flags, "quest flags") & 1 else [f"quest stopped (flags {flags:X})"]


def quest_count(row, expected):
    value = number(row.get("global"), "quest count")
    return [] if value == expected else [f"quest count {value}, expected {expected}, guest copy carries {row.get('copy')}"]


def drop_quest(row, dagger):
    for quest, aliases in row.items():
        if not isinstance(aliases, list):
            raise Missing(f"{quest} aliases unreadable")
        if [dagger, "Item"] in aliases:
            return int(quest)
    return None


def holds_drop(row, dagger):
    return [] if drop_quest(row, dagger) else [f"no Item alias holds dagger {dagger:X}"]


def category_index(names, category):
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


def sale(row, before):
    return balances(row) + gained(row["host player"], before)


def starting_counts(row):
    for who in HOLDERS:
        integer(row.get(who), who)
    return []


def plain_reward(row):
    tagged = named_stacks(row, lambda stack: stack["name"].startswith("[Q] "))
    return no_tags(tagged) or starting_counts(tagged)


def merchant_empty(stacks):
    return equals(stack_count(stacks, lambda st: True), 0, "merchant swords")
