"""Rendered chat, keyboard transitions and mouse movement."""
import math

from . import Missing
from .inventory import number, point
from .session import differences, field


def spoken(lines, name, text):
    if not isinstance(lines, list):
        raise Missing("unreadable chat lines")
    for line in lines:
        if (field(line, "text", str) == text and field(line, "speaker", str) == f"{name}:"
                and not field(line, "system", bool) and not field(line, "perished", bool)):
            return True
    return False


def delivery(lines, name, text):
    return [] if spoken(lines, name, text) else [f"no player line from {name!r} saying {text!r}"]


def abandoned(lines, text):
    if not isinstance(lines, list):
        raise Missing("unreadable chat lines")
    return [f"line abandoned with Escape appeared in chat: {text!r}"
            for line in lines if field(line, "text", str) == text]


def typed_in_place(row):
    moved = math.dist(point(row.get("before"), "before typing"), point(row.get("after"), "after typing"))
    return [] if moved <= 5 else [f"moved {moved:.2f} units while typing, expected at most 5"]


def hands(row):
    return differences(row, dict(equipping=False, unequipping=False))


def cursor(position):
    if not isinstance(position, (tuple, list)) or len(position) != 2:
        raise Missing(f"unreadable menu cursor {position!r}")
    return [number(axis, "cursor position") for axis in position]


def resting(position, point, reach=2):
    """The cursor already sits on that point (move_cursor's own reach): moving there makes no rollover."""
    return all(abs(round(t - p)) <= reach for t, p in zip(cursor(point), cursor(position)))


def off_row(point, width, scale):
    """A point a row's width to the left of the row's middle: outside the row, so coming back is a rollover."""
    return [round(point[0] - width * scale[0]), point[1]]


def moved(position, before):
    return [] if cursor(position) != cursor(before) else [f"menu cursor still at {before}"]
