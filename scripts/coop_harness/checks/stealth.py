"""A player's sneaking as its copy shows it, and the stealth eye another player never opens."""
import math

from . import compare_each
from .inventory import point
from .session import differences, field


def copy_sneaks(row, original, sneaking):
    """The same copy follows its owner. A respawned one would start in the owner's state."""
    if row.get("copy") is None:
        return ["no copy of the sneaking player"]
    return differences(row, dict(copy=original, sneaking=sneaking))


def watching(row):
    me, at = point(row.get("player"), "sneaker"), point(row.get("copy"), "observer")
    yaw = point(row.get("rotation"), "observer rotation")[2]
    dx, dy = me[0] - at[0], me[1] - at[1]
    gap = math.hypot(dx, dy)
    error = abs(math.remainder(yaw - math.atan2(dx, dy), math.tau))
    problems = differences(row, dict(high=True))
    if gap >= 400:
        problems.append(f"observer {gap:.1f} away, expected under 400")
    if error >= 0.5:
        problems.append(f"observer faces away by {error:.3f} radians, expected under 0.5")
    return problems


def hidden_eye(eye, *, watching=False):
    def source_problems(source):
        if field(source, "other_player", bool) and not field(source, "not_on_meter", bool):
            return [f"other player counted by stealth meter: {source}"]
        return []

    def problems(key):
        if key == "sources":
            return compare_each(field(eye, key, list), source_problems)
        level = field(eye, "level", int, float)
        return [] if level < 0 else [f"stealth eye shows detection level {level}"]

    return compare_each(("level", "sources") if watching else ("level",), problems)
