"""Run the installed WIAdditem03Say condition list with each player in range alone."""
from . import native_followers, pickup, population
from ..checks.world import package_problems
from ..common import LYDIA, OUTDOOR_CELL
from ..errors import Inconclusive
from ..evidence import until
from ..utilities import log


def run(ctx):
    """Check the nearest player's distance in Riverwood, including when both are away."""
    population.fresh(ctx, OUTDOOR_CELL)
    pickup.connect(ctx)
    npc = native_followers.spawn(ctx, int(LYDIA, 16))["host"]
    move_and_test(ctx, npc, "host", 1100, nearby="guest")
    move_and_test(ctx, npc, "guest", 1250, nearby=None)
    move_and_test(ctx, npc, "host", 100, nearby="host")


def move_and_test(ctx, npc, who, offset, nearby):
    actors = ctx.player_command("host", {"cmd": "population"})["actors"]
    anchor = population.one(actors, "form", npc)
    if not anchor or not anchor.get("position"):
        raise Inconclusive(f"Lost the package subject {npc:X}")
    x = anchor["position"][0] + offset
    ctx.console_on(who, f"player.setpos x {x:.0f}")
    row = until(ctx, f"WIAdditem03Say with {nearby or 'neither player'} in range",
                lambda: ctx.player_command("host", {"cmd": "package_condition", "actor": npc}),
                lambda row: package_problems(row, nearby), 15)
    log(f"WIAdditem03Say after {who} moved {row}")
