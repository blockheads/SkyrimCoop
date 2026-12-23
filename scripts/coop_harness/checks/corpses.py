"""A body raised by a spell and one dragged along the floor, as each game has them."""
import math

from . import compare_each
from .inventory import equals, integer, point

REANIMATED = 4  # SetReanimated 37490. IsDead 37483 counts it as alive.


def raised(rows):
    def up(who):
        row = rows[who]
        if "problem" in row:
            return [f"{who} {row['problem']}"]
        return (equals(row.get("dead"), False, f"{who} dead")
                + equals(integer(row.get("life"), f"{who} life state"), REANIMATED, f"{who} life state"))

    return compare_each(("host", "guest"), up)


def together(rows, limit):
    """The zombie's body on each game within `limit` of the other's, once each game shows one."""
    if problems := [f"{who} {row['problem']}" for who, row in rows.items() if "problem" in row]:
        return problems
    return near({who: row.get("position") for who, row in rows.items()}, limit)


def near(row, limit):
    """Two named bodies, or one body as two games have it."""
    (one, a), (other, b) = row.items()
    gap = math.dist(point(a, one), point(b, other))
    return [] if gap <= limit else [f"{other} {gap:.1f} from {one}, expected at most {limit}"]


def pulled(row, least):
    distance = math.dist(point(row.get("before"), "body before"), point(row.get("after"), "body after"))
    return [] if distance >= least else [f"body moved {distance:.1f}, expected at least {least}"]


def in_each_game(piles):
    return [f"no ash pile on {game or 'host'}" for game, refs in piles.items() if not refs]
