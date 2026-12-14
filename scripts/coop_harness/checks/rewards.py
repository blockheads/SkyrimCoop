"""Turn-in events, the recipient's bag and calibrated skill changes."""
import math

from . import Missing
from .dialogue import skill
from .story import expected, integer, number, point


def completion(rows):
    host, guest = rows["host"], rows["guest"]
    problems = []
    if not integer(host.get("runs"), "host runs"):
        problems.append("host ran no fragment")
    problems += expected(integer(guest.get("runs"), "guest runs"), 0, "guest fragment runs")
    for field in ("stages", "items_done"):
        if not integer(guest.get(field), f"guest {field}"):
            problems.append(f"guest received no native {field} events")
    return problems + expected(integer(guest.get("completions"), "guest completions"), 1, "guest completions")


def on_stage(position, goal, limit):
    gap = math.dist(point(position)[:2], point(goal)[:2])
    return [] if gap < limit else [f"{gap:g} from stage, expected under {limit}"]


def lute_levels(levels, before):
    if not before:
        raise Missing("no starting skills")
    return [p for name, value in before.items()
            for p in expected(levels.get(name), number(value, name) + 1, name)]


def lute_rewards(rows, before):
    return [f"{game or 'host'} {problem}" for game, levels in before.items()
            for problem in lute_levels(rows[game], levels)]


def skill_increased(after, before):
    return [] if skill(after) > skill(before) else [f"expected a skill gain, got {before} -> {after}"]


def calibrated_gains(rows, before, gains):
    problems = []
    for game, start in before.items():
        name = game or "host"
        level, xp = skill(rows.get(game))
        base, old_xp = skill(start)
        problems += expected(level, base, f"{name} level")
        wanted = number(gains.get(game), f"{name} calibration")
        if abs(xp - old_xp - wanted) > 0.001:
            problems.append(f"{name} gained {xp - old_xp:g} XP, calibrated {wanted:g}")
    return problems


def paid(gold, before):
    return [] if integer(gold, "picker gold") > before else [f"no payment, gold {before} -> {gold}"]


def claws(rows, before, picker):
    return [p for game, count in before.items() for p in expected(integer(rows.get(game), "claw count"),
            count + int(game != picker), f"{game or 'host'} claws")]
