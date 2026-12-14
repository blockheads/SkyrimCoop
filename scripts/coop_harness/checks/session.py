"""Roster, rendered party rows, chat and join notices."""
import math

from . import Missing


def field(row, key, *types):
    value = row.get(key) if isinstance(row, dict) else None
    if value is None or (types and type(value) not in types) or (type(value) is float and not math.isfinite(value)):
        raise Missing(f"unreadable {key} ({value!r})")
    return value


def differences(row, expected, label=""):
    """Report all observed mismatches even if a separate field is unavailable."""
    problems, gaps = [], []
    for key, want in expected.items():
        try:
            value = field(row, key, *((int, float) if type(want) is float else (type(want),)))
        except Missing as error:
            gaps.append(f"{label}{error}")
            continue
        if value != want:
            problems.append(f"{label}{key} was {value!r}, expected {want!r}")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def health_face(health):
    # Member::Face compares against float32 constants. In particular 0.90f is below 0.90.
    if health == 0:
        return "dead"
    for limit, face in ((0.15000000596046448, "very-tired"), (0.30000001192092896, "tired"),
                        (0.44999998807907104, "sad"), (0.6000000238418579, "neutral"),
                        (0.75, "happy"), (0.8999999761581421, "really-happy")):
        if health < limit:
            return face
    return "very-happy"


def panel_problems(row, host, level=None):
    players, members = field(row, "players", list), field(row, "members", list)
    problems = [f"expected one {kind}, saw {len(rows)}" for kind, rows in
                (("roster entry", players), ("visible party member", members)) if len(rows) != 1]
    if len(players) != 1:
        return problems
    player, = players
    name, health = field(player, "name", str), field(player, "health", int, float)
    problems += differences(player, {"host": host}, "roster ")
    if not name:
        problems.append("empty player name")
    if not 0 <= health <= 1:
        problems.append(f"health {health} outside [0, 1]")
    if len(members) == 1:
        expected = dict(name=name, badge="Host" if host else "", away=False, dead=health == 0,
                        mood=f"moods/{health_face(health)}.png")
        if level is not None:
            expected["level"] = f"Level {level}"
        problems += differences(members[0], expected, "panel ")
    return problems


def roster_health(players):
    if not isinstance(players, list) or len(players) != 1:
        raise Missing(f"expected one player for roster health, got {players}")
    return field(players[0], "health", float, int)


def damage_problems(row):
    health = roster_health(row["players"])
    return [] if 0 < health < row["before"] else [f"expected a health drop from {row['before']}, got {health}"]


def refusal_problems(row, plugin=None):
    status = field(row, "join", dict)
    problems = differences(row, row["attempt"])
    if plugin:
        return problems + differences(status, dict(state="refused", reason="mods_differ", details=[f"extra {plugin}"]))
    problems += differences(status, dict(state="refused", reason="refused"))
    if "full" not in field(status, "message", str):
        problems.append(f"expected a full party message, saw {status['message']!r}")
    return problems


def notice_problems(row, message):
    if not field(row, "shown", bool):
        return [f"message {message!r} is hidden"]
    return differences(row, {"text": message})


def clipboard_problems(lines, message):
    return [f"missing clipboard line {line!r}" for line in ("reason refused", f"message {message}") if line not in lines]


def stub_problems(walk):
    frames, stub = field(walk, "frames", list), field(walk, "stub_return", str)
    if not field(walk, "ends_at_stub", bool) or len(frames) != 2 or frames[-1] != stub:
        return [f"expected the walk to end at the stub ({stub}) after two frames, got {frames}"]
    return []


def chat_problems(row, refusal, expected):
    if not field(row, "open", bool):
        return ["chat is closed"]
    added = field(row, "added", list)
    if expected == 0 and len(added) == len(row["system"]):
        return ["chat lost the previous page"]
    count = added.count(refusal)
    return [] if count == expected else [f"added {count} refusal lines, expected {expected}"]


def button_problems(element):
    if not field(element, "shown", bool):
        return ["button is not shown"]
    box = field(element, "box", list)
    if len(box) != 4 or not all(type(v) in (int, float) and math.isfinite(v) for v in box):
        raise Missing("unreadable button bounds")
    return [] if min(box[2:]) > 0 else [f"empty button bounds {box}"]


def overlay_problems(row):
    problems = []
    if "Journal Menu" in field(row, "menus", list) or "Fader Menu" in row["menus"]:
        problems.append(f"menus still open {row['menus']}")
    return problems + differences(row, dict(input=True))
