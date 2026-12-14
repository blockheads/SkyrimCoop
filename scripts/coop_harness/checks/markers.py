"""Native map state, Scaleform movie properties and compass slots."""
import math

from . import Missing
from .barter import difference
from .dialogue import input_problems
from .inventory import menu_state, number, point
from .menus import world_map
from .session import field


def arrived(row, old):
    cell = field(row, "cell")
    problems = [f"still in cell {cell}"] if cell == old else []
    if not field(row, "players", list):
        problems.append("no installed party member")
    return problems + input_problems(row["input"])


def opened(row):
    if not field(row, "local_map", bool):
        return world_map(row)
    problems = menu_state(row.get("menus"), "MapMenu", True)
    if extra := set(row["menus"]) - {"HUD Menu", "MapMenu", "Cursor Menu"}:
        problems.append(f"menus covering the local map {sorted(extra)}")
    if not field(row, "local_map_ready", bool):
        problems.append("local controls not ready")
    return problems


def pin(state, present, placed=None):
    # MapStatus omits pin when cleared, but can also return early before the world is ready.
    if "pin" not in state:
        if not field(state, "players", list) and not field(state, "map_ready", bool):
            raise Missing("no installed party or open map to read the pin")
        return ["no marker"] if present else []
    current = field(state, "pin", dict)
    world = field(current, "world", int)
    at = point(current.get("position"), "marker")
    if not present:
        return [f"marker remains in world {world} at {at}"]
    if placed is None:
        return []
    problems = difference("marker world", world, field(placed, "world", int))
    gap = math.dist(at, point(placed.get("position"), "placed marker"))
    if gap >= 2:
        problems.append(f"marker {gap:.3f} units from placement, expected under 2")
    return problems


def compass(row):
    problems = difference("compass slots", field(row, "compass_count", int), 1)
    problems += difference("installed players", len(field(row, "players", list)), 1)
    if problems:
        return problems
    field(row, "compass_start", int)
    problems += difference("icon frame", number(row.get("frame"), "icon frame"), field(row, "compass_frame", int))
    for prop in ("alpha", "scale"):
        if number(row.get(prop), prop) <= 0:
            problems.append(f"icon {prop} {row[prop]}, expected positive")
    return problems


def party_player(row):
    players = field(row, "players", list)
    if len(players) != 1:
        return [f"expected one other player, found {len(players)}"]
    field(players[0], "id", int)
    return [] if field(players[0], "name", str) else ["empty player name"]


def named(row, name):
    problems = difference("map name", field(row, "name", str), name)
    for prop in ("visible", "text_visible"):
        # GFxValue can carry a Boolean or its numeric equivalent.
        problems += difference(prop, field(row, prop, bool, int, float), 1)
    return problems + difference("text alpha", number(row.get("text_alpha"), "text alpha"), 100)


def followed(row):
    changes = [abs(number(row["after"].get(axis), f"final {axis}") -
                   number(row["before"].get(axis), f"starting {axis}")) for axis in ("x", "y")]
    return [] if max(changes) > 0.01 else [f"map pin movement {changes}, expected over 0.01 on either axis"]


def local_ready(row):
    problems = difference("local controls ready", field(row, "ready", bool), True)
    for prop in ("alpha", "parent_alpha"):
        problems += difference(prop, number(row.get(prop), prop), 100)
    return problems


def enemy_count(row, expected):
    return difference("compass enemies", field(row, "enemies", int), expected)
