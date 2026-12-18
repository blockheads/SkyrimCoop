"""The Sleeping Giant Inn, with the host beside an outer wall."""
import math
from time import monotonic

from . import combat as play
from ..checks import death
from ..checks.combat import elapsed
from ..common import INN, ON_GROUND
from ..comparisons import distance
from ..errors import Inconclusive
from ..evidence import check, until
from .. import terrain
from ..utilities import log

WALL_REACH = 100.0  # the spot this far east of the host, at its height, is out of the map


def host_stands_by_outer_wall(ctx):
    """A flat spot with room to the west. A player put on the far side of the wall would fall out of the map."""
    ctx.scene(at=f"coc {INN}")
    scan = ctx.terrain_scan("host", radius=900.0, cell=20.0)
    floors, _ = terrain.walk(scan)
    here = ctx.my_position("host")
    nearest = sorted(terrain.open_floors(scan).items(), key=lambda spot: math.dist(terrain.centre(scan, *spot[0]), here[:2]))
    for (row, col), z in [spot for spot in nearest if roomy(floors, *spot)][:400]:
        x, y = terrain.centre(scan, row, col)
        if not outer_wall(ctx, x, y, z):
            continue
        ctx.put_player("host", [x, y, z])
        # The wall may push its capsule out. Where it rests must still qualify.
        rest = play.comes_to_rest(ctx, "[host] comes to rest", lambda: ctx.my_position("host"), 1.5, setup=True)
        if wall := outer_wall(ctx, *rest):
            return log(f"[host] stands at {rest}, west of an outer wall at {wall}")
    raise Inconclusive(f"no flat floor in the inn with an outer wall less than {WALL_REACH:g} east")


def roomy(floors, spot, z):
    row, col = spot
    level = [(row + r, col + c) for r in (-1, 0, 1) for c in (-2, -1, 0, 1)]
    level += [(row + r, col - c) for r in (-2, 0, 2) for c in range(1, 9)]
    return all(abs(floors.get(cell, 1e9) - z) < 4 for cell in level)


def outer_wall(ctx, x, y, z):
    """The wall's point, or None. An inner wall has a floor near this height on its far side."""
    wall = play.layer_ray(ctx, "host", [x, y, z + 60], [x + WALL_REACH, y, z + 60])
    if not wall["hit"] or wall["point"][0] - x < 40:
        return None
    beyond = play.layer_ray(ctx, "host", [x + WALL_REACH, y, z + 150], [x + WALL_REACH, y, z - 3000])
    return None if beyond["hit"] and abs(beyond["point"][2] - z) < 150 else wall["point"]


def expect_guest_on_hosts_side(ctx):
    """A clear line at chest height, read as soon as the guest is back."""
    host, guest = ctx.my_position("host"), ctx.my_position("guest")
    # Within 40 units no wall can stand between them (death.wall reads no ray), and on the host's own spot there is
    # no line to cast.
    ray = play.layer_ray(ctx, "guest", *play.chest_ray(host, guest)) if distance(host, guest) > 40 else None
    check(ctx, "the guest is back on the host's side of the wall",
          dict(host=host, guest=guest, gap=distance(host, guest), ray=ray), death.wall)


def expect_guest_stays_on_floor(ctx):
    """Three seconds of footing, judged by the deepest moment and the last one."""
    start, lowest = monotonic(), None

    def footing():
        nonlocal lowest
        here = ctx.my_position("guest")
        if here is None:
            raise Inconclusive("no guest position while measuring its footing")
        met = {}
        floor = ctx.floor_under("guest", here, above=60.0, below=3000.0, met=met)
        gap = play.measured(here[2] - floor[2], "floor gap")
        if lowest is None or gap < lowest[0]:
            lowest = gap, here, {key: met.get(key) for key in ("ref", "layer")}
        return dict(elapsed=monotonic() - start, deepest=lowest[0], at=lowest[1], floor=lowest[2], end_gap=gap,
                    state=ctx.local_player("guest").get("character_state"))

    last = until(ctx, "three seconds on its feet", footing, lambda row: elapsed(row["elapsed"], 3), 5)
    check(ctx, "the guest stands on the floor", last, lambda row: death.floor(row, ON_GROUND))
