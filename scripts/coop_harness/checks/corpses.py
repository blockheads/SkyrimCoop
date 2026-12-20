"""A body raised by a spell and one dragged along the floor, as each game has them."""
import math

from . import compare_each
from .inventory import equals, integer, point

REANIMATED = 4  # SetReanimated 37490. IsDead 37483 counts it as alive.


def raised(rows):
    def up(who):
        row = rows[who]
        if "copies" in row:
            return [f"{who} shows {row['copies']} copies of the zombie, expected 1"]
        return (equals(row.get("dead"), False, f"{who} dead")
                + equals(integer(row.get("life"), f"{who} life state"), REANIMATED, f"{who} life state"))

    return compare_each(("host", "guest"), up)


def near(row, limit):
    """Two named bodies, or one body as two games have it."""
    (one, a), (other, b) = row.items()
    gap = math.dist(point(a, one), point(b, other))
    return [] if gap <= limit else [f"{other} {gap:.1f} from {one}, expected at most {limit}"]


def pulled(row, least):
    distance = math.dist(point(row.get("before"), "body before"), point(row.get("after"), "body after"))
    return [] if distance >= least else [f"body moved {distance:.1f}, expected at least {least}"]
