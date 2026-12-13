"""Run the installed WIAdditem03Say condition list while only a guest is in range."""
from . import native_followers, pickup, population
from ..common import LYDIA, OUTDOOR_CELL
from ..utilities import log


def run(ctx):
    """In Riverwood, check WIAdditem03Say with only the guest nearby and then both players away."""
    population.fresh(ctx, OUTDOOR_CELL)
    pickup.connect(ctx)
    npc = native_followers.spawn(ctx, int(LYDIA, 16))["host"]
    last = {}

    def verdict(guest_close):
        nonlocal last
        last = ctx.player_command("host", {"cmd": "package_condition", "actor": npc})
        if not last["ready"] or len(last["guests"]) != 1:
            return False
        guest = last["guests"][0]["distance"]
        return (900 < last["host"] < 3000 and (guest < 600 if guest_close else 900 < guest < 3000)
                and last["near"] is guest_close and last["far"] is (not guest_close))

    def step(who, guest_close):
        actors = ctx.player_command("host", {"cmd": "population"})["actors"]
        anchor = population.one(actors, "form", npc)
        if not anchor:
            raise ctx.failure(f"Lost the package subject {npc:X}")
        x = anchor["position"][0] + (1100 if who == "host" else 1250)
        ctx.console_on(who, f"player.setpos x {x:.0f}")
        ctx.wait_for(f"WIAdditem03Say with {who} out of range", lambda: verdict(guest_close), 15,
                     explain=lambda: str(last))
        log(f"WIAdditem03Say after {who} moved {last}")

    step("host", True)
    step("guest", False)
