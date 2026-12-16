"""One character on its owner's game and its copy on another."""
from . import compare_each, difference
from .inventory import equals, equipped


def same_copy(row, original):
    """A copy seen once must stay the same actor."""
    if original is None or row["form"] == original:
        return []
    if row["form"] is None:
        return [f"copy {original:X} disappeared"]
    return [f"copy {original:X} replaced by {row['form']:X}"]


def shown(row):
    if row["form"] is None:
        return ["no copy shown"]
    return equals(row.get("has_3d"), True, "copy has a model")


def outfit(row, *, worn=None, removed=None):
    """Both games show the change, and the copy wears everything its owner wears."""
    def changed(who):
        return [f"{who} {problem}" for item, present in ((worn, True), (removed, False)) if item is not None
                for problem in equipped(row.get(who), item, present)]

    problems = compare_each(("owner", "copy"), changed)
    if not problems:
        problems += difference("copy equipment", sorted(set(row["copy"])), sorted(set(row["owner"])))
    return problems


def hands(row, weapon_state, drawn):
    """The owner finished the draw or sheathe and the copy shows it."""
    return compare_each((("weapon_state", weapon_state), ("drawn", drawn)),
                        lambda part: equals(row.get(part[0]), part[1], part[0]))
