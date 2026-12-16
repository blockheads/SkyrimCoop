"""Ingredient effects and enchantments a player has discovered."""
from . import Missing, compare_each
from .inventory import menu_state
from .session import differences, field


def effects(row):
    mask = field(row, "effects", int)
    if not 0 <= mask <= 0xF:
        raise Missing(f"invalid ingredient effects {mask}")
    return mask


def ingredient(row, required):
    actual = effects(row)
    return [] if actual & required == required else [f"expected ingredient effects {required:#x}, got {actual:#x}"]


def fire_damage(row, base):
    return differences(row, dict(form=base, known=True), "Fire Damage ")


def notice(row):
    problems = menu_state(row.get("menus"), "MessageBoxMenu", True)
    if problems:
        return problems
    text = field(row, "text", str)
    return [] if "You learned" in text else [f"expected learned-enchantment notice, saw {text!r}"]


def both(rows, learned, base):
    """An unreadable discovery cannot hide the loss of the other one."""
    compare = dict(ingredient=lambda row: ingredient(row, learned), enchantment=lambda row: fire_damage(row, base))
    return compare_each(compare, lambda kind: compare[kind](reading(rows, kind)))


def readable(rows):
    return compare_each(("ingredient", "enchantment"), lambda kind: [] if facts(rows, kind) else [f"no {kind}"])


def unchanged(rows, before):
    """What another player learned changes nothing for this one."""
    return compare_each(("ingredient", "enchantment"),
                        lambda kind: differences(facts(rows, kind), facts(before, kind), f"{kind} "))


def facts(rows, kind):
    row = reading(rows, kind)
    if kind == "ingredient":
        return dict(effects=effects(row))
    return dict(form=field(row, "form", int), known=field(row, "known", bool))


def reading(rows, kind):
    row = field(rows, kind, dict)
    if "gap" in row:
        raise Missing(f"{kind}: {row['gap']}")
    return row
