"""Readings from the original inventory, quit, death and save scenarios."""
from . import Missing, findings
from .dialogue import after_frames
from .inventory import equals, menu_state
from .session import differences, field


def copy_has(row, **expected):
    if not field(row, "copy", int):
        return ["host shows no guest copy"]
    return differences(row, expected, "guest copy ")


def no_loot(row):
    if menu_state(row.get("menus"), "ContainerMenu", False):
        return ["the guest's body opened as loot"]
    return after_frames(field(row, "frame", int), field(row, "start", int), 60)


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


def retained(rows, learned, base):
    """A later rejoin cannot hide knowledge missing in the newly loaded process."""
    lost, gaps = [], []
    for when in ("on load", "after rejoin"):
        for kind, compare, expected in (("ingredient", ingredient, learned), ("enchantment", fire_damage, base)):
            try:
                row = field(rows.get(when), kind, dict)
                if "gap" in row:
                    raise Missing(row["gap"])
                lost += [f"{when}: {p}" for p in compare(row, expected)]
            except Missing as error:
                gaps.append(f"{when} {kind}: {error}")
    return findings(lost, gaps)


def updates(row):
    """A frozen update or live overlap is a finding even if another counter is unavailable."""
    before, after = field(row, "before", dict), field(row, "after", dict)
    problems, gaps = [], []
    for name in ("total", "vm_missing", "frozen", "update_overlaps"):
        try:
            delta = field(after, name, int) - field(before, name, int)
        except Missing as error:
            gaps.append(str(error))
            continue
        if delta < 0:
            gaps.append(f"{name} counter reset across save")
        elif name == "total" and not delta:
            gaps.append("no between-frame session pump observed across the save")
        elif name == "vm_missing" and delta:
            gaps.append(f"the VM was unavailable for {delta} updates")
        elif name == "frozen" and delta:
            problems.append(f"{delta} full world updates while the VM was frozen")
        elif name == "update_overlaps" and delta:
            problems.append(f"full co-op world updates overlapped {delta} times")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def progress(row):
    return [f"[{who}] {p}" for who in ("host", "guest")
            for p in after_frames(field(row.get("now"), who, int), field(row.get("before"), who, int), 300)]


def inventory(row):
    problems, gaps = [], []
    for who in ("host", "guest"):
        try:
            before, after = field(row.get("before"), who, dict), field(row.get("after"), who, dict)
        except Missing as error:
            gaps.append(str(error))
            continue
        for item in sorted(before.keys() | after.keys()):
            if any(type(bag[item]) is not int for bag in (before, after) if item in bag):
                gaps.append(f"[{who}] item {item} has an unreadable count")
            elif before.get(item) != after.get(item):
                problems.append(f"[{who}] item {item} changed from {before.get(item)} to {after.get(item)}")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def beside_guest(row):
    problems = [f"{name} absent on host" for name in ("follower", "guest") if not field(row, name, dict)]
    if problems:
        return problems
    guest = field(row["guest"], "cell", int)
    if not guest:
        return ["guest copy in transit"]
    return equals(row["follower"].get("cell"), guest, "follower cell")
