"""Judge a whole table of kill moves at once, so one wrong move hides neither another nor a lost reading."""
from itertools import dropwhile, pairwise

from . import Missing, compare_each
from .inventory import number

CLOCK_GAP = 0.05
FROZEN = 0.5  # Seconds in one frame. At 24 frames a second a frame lasts 0.04.


def slowest(entries, game):
    """The slowest this game's clock ran. The last kill cam can still be ending as the trace starts."""
    speeds = [number((entry.get("state") or {}).get("time"), f"[{game or 'host'}] clock") for entry in entries
              if entry["game"] == game and entry["kind"] == "game"]
    return number(min(dropwhile(lambda speed: speed < 1, speeds), default=None), f"[{game or 'host'}] clock")


def longest_frame(entries):
    """The longest either game stood still, from its player's place in each frame."""
    frames = {game: [entry["time"] for entry in entries if entry["game"] == game and entry["kind"] == "pos"]
              for game in ("", "client")}
    return max((later - sooner for times in frames.values() for sooner, later in pairwise(times)), default=0)


def clocks_apart(host, guest):
    """A kill cam slows every game's clock as much (features/time R3)."""
    if abs(host - guest) <= CLOCK_GAP + 1e-9:
        return []
    return [f"slowest clock {host:g} on the host, {guest:g} on the guest"]


def every_move_played(table):
    """The player's swings picked every kill move of the table."""
    if not table["rows"]:
        raise Missing("no table row was swung")
    played = {swing["action"] for swing in table["swings"]}

    def row_problems(row):
        what = row["row"]
        missed = [event for event in row["events"] if event not in played]
        if missed and table["halted"]:
            raise Missing(f"{what}: cut short before {missed}")
        if not row["paired"]:
            return [f"{what}: no kill move in {row['swings']} swings"]
        return [f"{what}: never picked {event}" for event in missed]

    return compare_each(table["rows"], row_problems)


def nobody_died(table):
    """The table was swung to its end by living players."""
    if not table["halted"]:
        return []
    if table["died"]:
        return [table["halted"]]
    raise Missing(table["halted"])


def shown_alike(table):
    """Both games showed the pair, its blow, the death, the resting body and the attacker walking on alike, and their
    clocks slowed together."""
    return [f"{swing['row']}, {swing['action'] or 'no kill move'}: {problem}"
            for swing in table["swings"] for problem in swing["problems"]]


def a_clock_slowed(table):
    """A kill cam was seen, or no swing compared slowed clocks."""
    if not any(min(swing["slowest"].values()) < 1 - CLOCK_GAP for swing in table["swings"] if swing["action"]):
        raise Missing("no kill cam slowed a clock")
    return []
