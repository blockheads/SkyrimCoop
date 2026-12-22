"""Lydia in Riverwood, with the installed WIAdditem03Say package's distance to the player judged for the party."""
from ..checks.population import one
from . import native_followers, pickup, population
from ..checks.world import package_problems
from ..common import LYDIA, OUTDOOR_CELL
from ..errors import Inconclusive
from ..evidence import until
from ..utilities import log


def lydia_in_riverwood(ctx):
    population.fresh(ctx, OUTDOOR_CELL)
    pickup.connect(ctx)
    return PackageSubject(ctx, native_followers.spawn(ctx, int(LYDIA, 16))["host"])


class PackageSubject:
    """Its package asks whether the player is within 600 units, and whether it is beyond 900."""

    def __init__(self, ctx, npc):
        self.ctx, self.npc = ctx, npc

    def put_player(self, who, distance):
        actors = self.ctx.player_command("host", {"cmd": "population"})["actors"]
        anchor = one(actors, "form", self.npc)
        if not anchor or not anchor.get("position"):
            raise Inconclusive(f"Lost the package subject {self.npc:X}")
        self.ctx.console_on(who, f"player.setpos x {anchor['position'][0] + distance:.0f}")

    def expect_near(self, who):
        """One player in range is enough, whichever it is."""
        self._judge(who)

    def expect_nobody_near(self):
        self._judge(None)

    def _judge(self, nearby):
        row = until(self.ctx, f"WIAdditem03Say with {nearby or 'neither player'} in range",
                    lambda: self.ctx.player_command("host", {"cmd": "package_condition", "actor": self.npc}),
                    lambda row: package_problems(row, nearby), 15)
        log(f"WIAdditem03Say with {nearby or 'neither player'} in range: {row}")
