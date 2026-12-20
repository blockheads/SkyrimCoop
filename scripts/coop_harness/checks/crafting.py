"""The recipe list of a crafting station and who ended up with what it made."""
from . import Missing
from .inventory import number


def whole(value, label):
    """Flash hands every number over as a float."""
    if not float(number(value, label)).is_integer():
        raise Missing(f"unreadable {label} {value!r}")
    return int(value)


def beside(spot, foot, step=30):
    """A spot on the station's own floor. One a step higher is on top of the station."""
    if len(spot) != 3 or len(foot) != 3:
        raise Missing(f"no spot beside the station ({spot!r}, {foot!r})")
    rise = number(spot[2], "spot height") - number(foot[2], "station height")
    return [] if abs(rise) <= step else [f"stands {rise:.0f} units above the station's foot"]


def recipe(entries, name):
    """The index of the recipe in the station's one list of all categories."""
    for index, entry in enumerate(entries):
        if not isinstance(entry.get("text"), str):
            raise Missing(f"recipe {index} has no name")
        if entry["text"] == name:
            return index
    raise Missing(f"no {name} among {[entry['text'] for entry in entries]}")


def in_category(flag, category):
    """The menu shows a recipe under every category whose flag it carries."""
    return bool(whole(flag, "recipe flag") & whole(category, "category flag"))


def makeable(enabled):
    if type(enabled) not in (bool, int, float) or enabled not in (0, 1):
        raise Missing(f"no enabled flag ({enabled!r})")
    return [] if enabled else ["the recipe is greyed out"]


def forged(before, after, count=1):
    """The smith gains the item, in the bag and in the host's record of it. The host gains nothing."""
    problems = []
    for holder, gain in (("guest", count), ("record", count), ("host", 0)):
        change = whole(after.get(holder), f"{holder} count") - whole(before.get(holder), f"{holder} starting count")
        if change != gain:
            problems.append(f"{holder} gained {change}, expected {gain}")
    return problems
