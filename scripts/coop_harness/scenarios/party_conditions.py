"""Run the installed WIAdditem03Say condition list with each player in range alone."""
from . import native_followers, pickup, population
from ..common import LYDIA, OUTDOOR_CELL
from ..utilities import log


def run(ctx):
    """Check the nearest player's distance in Riverwood, including when both are away."""
    population.fresh(ctx, OUTDOOR_CELL)
    pickup.connect(ctx)
    npc = native_followers.spawn(ctx, int(LYDIA, 16))["host"]
    last = {}

    def distance_ok(distance, close):
        return 0 <= distance < 600 if close else 900 < distance < 3000

    def verdict(nearby):
        nonlocal last
        last = ctx.player_command("host", {"cmd": "package_condition", "actor": npc})
        if not last["ready"] or len(last["guests"]) != 1:
            return False
        near = nearby is not None
        return (distance_ok(last["host"], nearby == "host")
                and distance_ok(last["guests"][0]["distance"], nearby == "guest")
                and last["near"] is near and last["far"] is (not near))

    def step(who, offset, nearby):
        actors = ctx.player_command("host", {"cmd": "population"})["actors"]
        anchor = population.one(actors, "form", npc)
        if not anchor:
            raise ctx.failure(f"Lost the package subject {npc:X}")
        x = anchor["position"][0] + offset
        ctx.console_on(who, f"player.setpos x {x:.0f}")
        ctx.wait_for(f"WIAdditem03Say with {nearby or 'neither player'} in range", lambda: verdict(nearby), 15,
                     explain=lambda: str(last))
        log(f"WIAdditem03Say after {who} moved {last}")

    step("host", 1100, "guest")
    step("guest", 1250, None)
    step("host", 100, "host")
