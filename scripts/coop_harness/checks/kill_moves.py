"""Judge a whole table of kill moves at once, so one wrong move hides neither another nor a lost reading."""
import math

from . import Missing, compare_each, findings
from .inventory import number

CLOCK_GAP = 0.05


def slowest(entries, game):
    """A gap anywhere in the trace could be the slowest frame."""
    speeds = [(entry.get("state") or {}).get("time") for entry in entries
              if entry["game"] == game and entry["kind"] == "game"]
    if not all(type(speed) in (int, float) and math.isfinite(speed) for speed in speeds):
        return None
    return min(speeds, default=None)


def label(swing):
    return f"[{swing['attacker']}] {swing['row']}, {swing.get('action') or 'no kill move'}"


def every_move_played(table):
    """Each player's swings picked every kill move of the table."""
    if not table["rows"]:
        raise Missing("no table row was swung")
    played = {(swing["attacker"], swing["action"]) for swing in table["swings"]}

    def row_problems(row):
        what = f"[{row['attacker']}] {row['row']}"
        missed = [event for event in row["events"] if (row["attacker"], event) not in played]
        if row["gap"]:
            raise Missing(f"{what}: cut short before {missed}")
        if not row["paired"]:
            return [f"{what}: no kill move in {row['swings']} swings"]
        return [f"{what}: never picked {event}" for event in missed]

    return compare_each(table["rows"], row_problems)


def nobody_died(table):
    """The table was swung to its end by living players."""
    if not table.get("halted"):
        return []
    if table["died"]:
        return [table["halted"]]
    raise Missing(table["halted"])


def shown_alike(table):
    """Both games showed the pair, its blow, the death, the resting body and the attacker walking on alike."""
    def swing_problems(swing):
        if swing.get("gap"):
            raise Missing(f"{label(swing)}: {swing['gap']}")
        return [f"{label(swing)}: {problem}" for problem in swing["problems"]]

    return compare_each(table["swings"], swing_problems)


def clocks_slow_together(table):
    """A kill cam slows every game's clock as much (features/time R3). One has to be seen slowing them."""
    slowed = False

    def swing_problems(swing):
        nonlocal slowed
        host, guest = (number(swing["slowest"].get(who), f"{label(swing)}: {who} clock") for who in ("host", "guest"))
        slowed = slowed or min(host, guest) < 1 - CLOCK_GAP
        if abs(host - guest) <= CLOCK_GAP + 1e-9:
            return []
        return [f"{label(swing)}: slowest clock {host:g} on the host, {guest:g} on the guest"]

    played = [swing for swing in table["swings"] if swing.get("action")]
    problems, gaps = [], []
    try:
        problems = compare_each(played, swing_problems)
    except Missing as error:
        gaps.append(str(error))
    if not slowed:
        gaps.append("no kill cam slowed a clock")
    return findings(problems, gaps)
