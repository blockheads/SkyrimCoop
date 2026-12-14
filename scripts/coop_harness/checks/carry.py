"""Physical grip, copy identity and motion during a keyboard carry."""
import math

from . import Missing
from .gait import walks
from .inventory import counts, equals, integer, number, point
from .pickup import PLAYERS, available_problems, matches, taken_problems, view


def separation(left, right, label):
    return math.dist(point(left, label), point(right, label))


def turn(left, right):
    return abs(math.remainder(number(left.get("yaw"), "yaw") - number(right.get("yaw"), "yaw"), math.tau))


def one_copy(row):
    copies = row.get("copies")
    if not isinstance(copies, list) or len(copies) != 1 or not isinstance(copies[0], dict):
        raise Missing(f"expected one copy, saw {copies!r}")
    return copies[0]


def player_problems(row, owner, player):
    if isinstance(row.get("copies"), list) and len(row["copies"]) != 1:
        return [f"expected one copy of player {player}, saw {len(row['copies'])}"]
    copy = one_copy(row)
    problems = equals(copy.get("player"), player, "copy player")
    problems += equals(copy.get("ready"), True, f"player {player} copy ready")
    if copy.get("ready") is False and "root" not in copy:
        return problems
    for field in ("looks", "outfit", "hands", "state", "process"):
        problems += equals(copy.get(field), True, f"player {player} copy {field}")
    for field, limit in (("position", 8), ("root", 12)):
        gap = separation(copy.get(field), owner.get("position"), f"player {player} {field}")
        if gap >= limit:
            problems.append(f"player {player} copy {field} off by {gap:.2f}, expected < {limit}")
    if (angle := turn(copy, owner)) >= 0.1:
        problems.append(f"player {player} copy yaw off by {angle:.3f}, expected < 0.1")
    return problems


def loose(rows, guest):
    problems = available_problems(rows, 1)
    for who, player, owner in (("host", guest, "guest"), ("guest", 1, "host")):
        point(rows[who].get("body"), f"{who} tankard body")
        problems += player_problems(rows[who], rows[owner], player)
    return problems


def grip(rows, before, guest):
    actual, expected = {}, {}
    for who in PLAYERS:
        row = view(rows, who)
        original = integer(view(before, who).get("carried_base"), f"{who} original total")
        fields = dict(held=who == "guest", holder=guest, present=True, carried_base=original, expected_base=original)
        if row.get("known") is False:
            fields = dict(known=True)
        for field, value in fields.items():
            actual[f"{who} {field}"] = row.get(field)
            expected[f"{who} {field}"] = value
    return counts(actual, expected)


def uninterrupted(rows, before, guest, start):
    """Keep any proven loss of grip or replacement even when the other reading is incomplete."""
    problems, gaps = [], []
    try:
        problems += grip(rows, before, guest)
    except Missing as error:
        gaps.append(str(error))
    try:
        problems += continuity(start["host"], view(rows, "host"))
    except Missing as error:
        gaps.append(str(error))
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def carrying_problems(rows, before, guest):
    return grip(rows, before, guest) + pose(rows, guest)


def pose(rows, guest):
    problems = []
    host, owner = rows["host"], rows["guest"]
    gap = separation(host.get("body"), owner.get("body"), "tankard body")
    if gap >= 10:
        problems.append(f"tankard bodies {gap:.2f} apart, expected < 10")
    return problems + player_problems(host, owner, guest)


def identity(first, last):
    expected = {key: integer(first.get(key), key) for key in ("registration", "form")}
    return [f"guest copy {problem}" for problem in counts(last, expected)]


def continuity(start, end):
    copies = end.get("copies")
    if isinstance(copies, list) and len(copies) != 1:
        return [f"lost the original guest copy, now {len(copies)} copies"]
    return identity(one_copy(start), one_copy(end))


def motion(start, end):
    return continuity(start, end) + travel(start, end)


def travel(start, end):
    first, last = one_copy(start), one_copy(end)
    problems = []
    for label, distance in (("copy", separation(first.get("root"), last.get("root"), "guest root")),
                            ("tankard", separation(start.get("body"), end.get("body"), "tankard body"))):
        if distance <= 20:
            problems.append(f"{label} travelled {distance:.2f}, expected > 20")
    if (angle := turn(first, last)) <= 0.12:
        problems.append(f"copy turned {angle:.3f}, expected > 0.12")
    return problems


def skeleton(copy):
    for field in ("form", "registration", "model", "graph"):
        integer(copy.get(field), f"guest copy {field}")
    return []


def walking(row):
    copy, gait = view(row, "copy"), row.get("gait")
    skeleton(copy)
    if not isinstance(gait, dict):
        raise Missing(f"no gait reading for guest copy {copy['form']:X}")
    for field in ("registration", "model", "graph"):
        integer(gait.get(field), f"gait {field}")
    for field in ("frames", "travelled", "feet", "played_tick", "first_tick"):
        number(gait.get(field), f"gait {field}")
    if walks(copy, gait):
        return []
    return [f"expected walking feet and advancing playback on the original skeleton {copy['form']:X}, got {gait}"]


def released(before, rows):
    problems = taken_problems(before, rows, "host", 1)
    for who in PLAYERS:
        if rows[who].get("known") is not False:
            problems += equals(rows[who].get("holder"), 0, f"{who} holder")
    return problems


def traffic(rows):
    for when in ("before", "after"):
        for who in PLAYERS:
            row = view(rows[when], who)
            integer(row.get("ms"), f"{who} heartbeat {when}")
            integer(row.get("sent"), f"{who} sent {when}")
    return []


def aim_points(row):
    for key in ("body", "eye"):
        point(row.get(key), key)
    return []


def shows_player(row, owner, number):
    return matches(player_problems, row, owner, number)


def carrying(rows, before, guest):
    return matches(carrying_problems, rows, before, guest)


def moved(start, end):
    return matches(motion, start, end)
