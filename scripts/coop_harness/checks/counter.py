"""Lucan's counter idles as each game's trace and animation stream recorded them."""
from . import Missing, compare_each, findings
from .dialogue import clip_coverage, clip_mismatches, clip_starts, skipped_clips
from .inventory import number


def _clips(entries, game):
    return [entry["clips"] for entry in entries if entry["game"] == game and entry["kind"] == "clips"]


def plays_clip(row, name):
    """Each traced game has shown a clip of that family."""
    return [f"[{game or 'host'}] never showed {name}" for game in row["games"]
            if not any(name in clip for clips in _clips(row["entries"], game) for clip in clips)]


def latest_clips(row, expected):
    problems = []
    for game in row["games"]:
        shown = _clips(row["entries"], game)
        if not shown:
            raise Missing(f"[{game or 'host'}] no clip readings")
        if shown[-1] != expected:
            problems.append(f"[{game or 'host'}] plays {shown[-1]}, expected {expected}")
    return problems


def crossings(entries, game, clip):
    """The moments that game's Lucan started the clip."""
    if not _clips(entries, game):
        raise Missing(f"[{game or 'host'}] no clip readings")
    return [at for at, started in clip_starts(entries, game, "Lucan") if started == clip]


def readable_heading(yaw):
    number(yaw, "Lucan's heading")
    return []


def graph_retired(rows, owner):
    """The harness keeps the last row of a graph that stopped. Only one still on its stream plays."""
    mine = [row for row in rows if row["actor"] == owner["actor"]]
    if any(type(row.get("on_stream")) is not bool for row in mine):
        raise Missing(f"copy of {owner['actor']}: unreadable on_stream")
    return [f"copy of {owner['actor']} still playing"] if any(row["on_stream"] for row in mine) else []


def watched_through(row, moment):
    """Any reading shows a game was traced, whether or not its clips changed."""
    problems = []
    for game in row["games"]:
        end = max((entry["time"] for entry in row["entries"] if entry["game"] == game), default=0.0)
        if end < moment:
            problems.append(f"[{game or 'host'}] trace stops {moment - end:.3f}s short")
    return problems


def same_clips(entries, actors, since):
    """Blended walks and turns are left out: variables weigh them and no one starts them."""
    return compare_each((lambda: [f"missing clip file {clip}" for clip in skipped_clips(entries)],
                         lambda: clip_mismatches(entries, since=since)[0],
                         lambda: findings([], clip_coverage(entries, actors))), lambda compare: compare())
