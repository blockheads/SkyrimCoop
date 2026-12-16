"""Turn-in events and what each player gains from them."""
import math

from . import Missing, compare_each, findings
from .inventory import lines_since, message
from .items import PLAYERS
from .story import expected, integer, number, point, present


def completion(rows):
    def event(key):
        who, field = key
        row = rows.get(who)
        count = integer(row.get(field) if isinstance(row, dict) else None, f"{who} {field}")
        if who == "host":
            return [] if count else ["host ran no fragment"]
        if field == "runs":
            return expected(count, 0, "guest fragment runs")
        if field == "completions":
            return expected(count, 1, "guest completions")
        return [] if count else [f"guest received no native {field} events"]

    return compare_each((("host", "runs"), ("guest", "runs"), ("guest", "stages"),
                         ("guest", "items_done"), ("guest", "completions")), event)


def on_stage(position, goal, limit):
    gap = math.dist(point(position)[:2], point(goal)[:2])
    return [] if gap < limit else [f"{gap:g} from stage, expected under {limit}"]


def lute_rewards(rows, before):
    def player(game):
        levels = rows.get(game)
        if not before[game] or not isinstance(levels, dict):
            raise Missing(f"{game or 'host'} missing skills")

        def skill(name):
            label = f"{game or 'host'} {name}"
            return expected(levels.get(name), number(before[game][name], label) + 1, label)

        return compare_each(before[game], skill)

    if not before:
        raise Missing("no starting skills")
    return compare_each(before, player)


def readable_perks(rows):
    for who in PLAYERS:
        if not isinstance(rows.get(who), list):
            raise Missing(f"{who} perks unreadable")
    return []


def perk_everywhere(rows, perk, owned=True):
    return compare_each(PLAYERS, lambda who: present(rows.get(who), perk, f"{who} perks", wanted=owned))


def same_gold_for_all(row, before):
    """The same amount for every player, and the host's record of the guest agrees."""
    gains, gaps = {}, []
    for who in (*PLAYERS, "record"):
        try:
            gains[who] = integer(row.get(who), f"{who} gold") - integer(before.get(who), f"{who} gold before")
        except Missing as error:
            gaps.append(str(error))
    problems = [f"{who} gained {gain} gold, expected a reward" for who, gain in gains.items() if gain <= 0]
    if len(set(gains.values())) > 1:
        problems.append(f"unequal rewards {gains}")
    return findings(problems, gaps)


def announced(lines, before, text):
    """A line since the quest began. An earlier reward can have left the same one."""
    if not isinstance(lines, list) or not isinstance(before, list):
        raise Missing("unreadable chat around the reward")
    return message(lines_since(before, lines), text, suffix=True)
