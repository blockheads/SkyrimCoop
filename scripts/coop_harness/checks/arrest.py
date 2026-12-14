"""Arrest topics, the visible mouse choice and both games after travel."""
import math

from . import Missing
from .barter import difference
from .dialogue import field, input_both
from .inventory import counts, point
from .session import differences
from .story import integer
from .travel import changed, together as copies


def choices(lines, topics):
    if not isinstance(lines, list) or any(not line or type(line[0]) is not int for line in lines):
        raise Missing("unreadable arrest choices")
    shown = {line[0] for line in lines}
    return [f"guard omitted topic {topic:X}" for topic in topics if topic not in shown]


def highlight(row):
    requested, selected = field(row, "requested", dict), field(row, "selected", dict)
    return differences({"highlighted topic": (selected.get("swf") or {}).get("cursor"),
                        "rendered text": row.get("rendered_text")},
                       {"highlighted topic": field(requested, "topic"), "rendered text": field(requested, "text", str)})


def together(rows, destination, *, controls=True):
    problems = copies(rows, same_cell=False)
    for who in ("host", "guest"):
        problems += difference(f"{who} cell", field(rows[who], "cell"), destination)
    return problems + (input_both(rows) if controls else [])


def route(row, outcome, faction, *, cell=None):
    """A fine and resistance must never start a sentence. Only some routes name a cell."""
    state = field(row, "state", dict)
    observed, expected = {}, {}
    if cell is not None:
        observed["destination"], expected["destination"] = row.get("destination"), cell
    if outcome == "jail":
        observed["jail faction"], expected["jail faction"] = state.get("faction"), faction
        sentence = state.get("sentence")
        observed["positive sentence"] = sentence > 0 if type(sentence) is int else None
        expected["positive sentence"] = True
    else:
        observed["sentence"], expected["sentence"] = state.get("sentence"), 0
    return differences(observed, expected)


def jailed(places):
    gap = math.dist(point(places.get("host"), "host"), point(places.get("guest"), "guest"))
    return [] if gap <= 100 else [f"prisoners {gap:.1f} units apart, limit 100"]


def released(row, prison):
    views = field(row, "views", dict)
    cell = field(field(views, "host", dict), "cell")
    return counts(row, {"sentence": 0}) + changed(cell, prison) + together(views, cell)


def drawing(frames, before):
    problems = []
    for who in ("host", "guest"):
        delta = integer(frames.get(who), f"{who} frame") - integer(before.get(who), f"{who} first frame")
        if delta <= 3:
            problems.append(f"{who} advanced {delta} frames, need > 3")
    return problems


def restored(row, home, previous):
    views = field(row, "views", dict)
    worlds = field(row, "worlds", dict)
    world = field(worlds, "host")
    if not previous:
        raise Missing("no world before reload")
    problems = [f"no new world after {previous}"] if world in (0, previous) else []
    return problems + difference("guest world", field(worlds, "guest"), world) + together(views, home)
