"""Rendered chat, keyboard transitions and mouse movement."""
import math

from . import Missing
from .inventory import equals, number, point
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
    return [] if moved <= 5 else [f"guest moved {moved:.2f} units while typing, expected at most 5"]


def hands(row):
    return differences(row, dict(equipping=False, unequipping=False))


def drawn(row, expected, original):
    if row.get("copy") is None:
        return ["guest shows no host copy"]
    if original is not None and row["copy"] != original:
        return [f"guest replaced host copy {original:X} with {row['copy']:X}"]
    return equals(row.get("drawn"), expected, "host copy weapon drawn")


def cursor(position):
    if not isinstance(position, (tuple, list)) or len(position) != 2:
        raise Missing(f"unreadable menu cursor {position!r}")
    return [number(axis, "cursor position") for axis in position]


def moved(position, before):
    return [] if cursor(position) != cursor(before) else [f"menu cursor still at {before}"]
