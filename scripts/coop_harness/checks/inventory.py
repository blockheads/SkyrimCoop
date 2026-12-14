"""Inventory, equipment and loose object observations."""
import math

from . import Missing
from .barter import difference


def integer(value, label):
    if type(value) is not int:
        raise Missing(f"{label} unreadable ({value!r})")
    return value


def number(value, label):
    if type(value) not in (int, float) or not math.isfinite(value):
        raise Missing(f"{label} unreadable ({value!r})")
    return value


def point(value, label):
    if not isinstance(value, (list, tuple)) or len(value) != 3:
        raise Missing(f"{label} needs three coordinates, got {value!r}")
    return [number(x, label) for x in value]


def equals(value, expected, label="value"):
    if type(value) is not type(expected):
        raise Missing(f"{label} unreadable ({value!r})")
    return difference(label, value, expected)


def ready(value):
    return equals(value, True, "ready")


def counts(row, expected):
    """One entry per required holder. A missing copy is different from an empty bag."""
    problems = []
    gaps = []
    for who, count in expected.items():
        try:
            problems += equals(row.get(who), count, who)
        except Missing as error:
            gaps.append(str(error))
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def menu_state(menus, menu, opened):
    if not isinstance(menus, list) or not all(isinstance(m, str) for m in menus):
        raise Missing(f"cannot read open menus ({menus!r})")
    return difference(f"{menu} open", menu in menus, opened)


def balances(row, expected=None):
    """A purse has two views, on the owner and on the other game's copy."""
    problems = []
    for owner, viewer, game in (("host", "client", ""), ("client", "host", "client")):
        count = integer(row.get(f"{owner} player"), f"{owner} purse")
        problems += equals(row.get(f"{viewer} copy"), count, f"{viewer} copy of {owner}")
        if expected is not None:
            problems += equals(count, expected[game], f"{owner} purse")
    return problems


def has_ref(refs):
    if not isinstance(refs, list) or any(type(ref) is not int or ref <= 0 for ref in refs):
        raise Missing(f"unreadable references {refs!r}")
    return [] if refs else ["no new reference"]


def alias_holds(row, ref):
    return equals(row.get("ref"), ref, "alias reference")


def heirloom(stack, expected):
    problems = []
    for field in ("item", "name", "enchantment", "enchant_charge"):
        problems += equals(stack.get(field), expected[field], field)
    for field, tolerance in (("health", 0.01), ("charge", 1)):
        value = number(stack.get(field), field)
        if abs(value - expected[field]) >= tolerance:
            problems.append(f"{field} {value}, expected {expected[field]} within {tolerance}")
    return problems


def dropped(stacks, expected):
    if not isinstance(stacks, list):
        raise Missing("unreadable dropped stack")
    return heirloom(stacks[0], expected) if stacks else ["no dropped stack"]


def duplicate_swords(refs):
    if len(refs) > 1:
        return [f"{len(refs)} new iron swords lie in the world: " + ", ".join(f"{ref:X}" for ref in sorted(refs))]
    return []


def equipped(equipment, item, present):
    if not isinstance(equipment, list) or any(type(i) is not int for i in equipment):
        raise Missing(f"unreadable equipment {equipment!r}")
    return difference(f"{item:X} equipped", item in equipment, present)


def worn(equipment, item, removed=None):
    problems = equipped(equipment, item, True)
    if removed is not None and removed in equipment:
        problems.append(f"{removed:X} still equipped")
    return problems


def same_equipment(row, helmet):
    problems = [f"{who} {problem}" for who in ("owner", "copy") for problem in worn(row.get(who), helmet)]
    return problems + difference("copy equipment", sorted(set(row["copy"])), sorted(set(row["owner"])))


def outfit(n):
    return [] if integer(n, "worn pieces") >= 2 else [f"only {n} pieces worn, expected at least two"]


def armor(row, hide, iron, original=None):
    form = row.get("form")
    if original is not None and form is None:
        return [f"guest copy {original} disappeared"]
    integer(form, "guest copy")
    problems = [] if original is None else equals(form, original, "guest copy")
    if problems and row.get("equipment") is None:
        return problems
    return problems + worn(row.get("equipment"), hide, iron)


def through_snapshot(row, start):
    frame = integer(row.get("frame"), "frame")
    return [] if frame > start + 300 else [f"frame {frame}, waiting past {start + 300}"]


def resting(body):
    point(body.get("position"), "rest position")
    return equals(body.get("awake"), False, "body awake")


def near_rest(body, rest):
    distance = math.dist(point(body.get("position"), "twin position"), rest)
    return [] if distance < 5 else [f"twin {distance:.2f} from rest {rest}, expected < 5"]


def drift(row):
    if row.get("samples") == 0:
        raise Missing("no positions during the rest watch")
    rest = point(row.get("rest"), "rest position")
    low = rest[2] - point(row["lowest"], "lowest position")[2]
    distance = math.dist(point(row["farthest"], "farthest position"), rest)
    problems = []
    if low > 5:
        problems.append(f"sword fell {low:.1f} below rest")
    if distance > 5:
        problems.append(f"sword {distance:.1f} from rest at {row['at']:.1f}s")
    return problems


def lock(row, locked):
    problems = equals(row.get("locked"), locked, "door locked")
    if locked:
        problems += equals(row.get("has_lock"), True, "door has lock")
        problems += equals(row.get("lock_level"), 50, "lock level")
    return problems


def saved_lock(data):
    if not isinstance(data, str) or not data or len(data) % 2 or any(x not in "0123456789abcdefABCDEF" for x in data):
        raise Missing("missing or invalid lock bytes")
    return []


def lines_since(before, after):
    """Chat keeps the last 50 lines. The earlier lines may have scrolled away."""
    for kept in range(min(len(before), len(after)), -1, -1):
        if after[:kept] == before[len(before) - kept:]:
            return after[kept:]
    return after


def message(lines, text, *, prefix=None, suffix=False):
    if not isinstance(lines, list) or not all(isinstance(line, str) for line in lines):
        raise Missing("unreadable messages")
    for line in lines:
        if prefix is not None and not line.startswith(prefix):
            continue
        if (line.endswith(text) if suffix else text in line):
            return []
    return [f"missing message {(prefix or '') + text!r}"]


def spend_chat(lines, before, spender):
    if not isinstance(before, list) or not isinstance(lines, list):
        raise Missing("unreadable chat around the spend")
    return message(lines_since(before, lines), " 30 gold", prefix=f"{spender} ", suffix=True)


def gained(count, before):
    return [] if integer(count, "count") > before else [f"count {count} did not increase from {before}"]


def raw_count(n, label):
    if integer(n, label) < 0:
        return [f"{label} is negative ({n})"]
    return []


def gone(refs, ref):
    return [f"{ref:X} still present"] if ref in refs else []


def fewer_menus(count, before):
    return [] if count < before else [f"{count} menus open, expected fewer than {before}"]
