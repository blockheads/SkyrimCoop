"""A wolf in the host's cells outside Riverwood, before and after the guest loads them."""
from contextlib import contextmanager
from time import monotonic

from . import expectations
from .travel import visiting
from ..checks import npcs as rules
from ..common import OUTDOOR_CELL
from ..errors import cleanup
from ..evidence import check, until
from ..utilities import log

# The host stands in cells the guest has not loaded from Riverwood. Lift each player first, clear of the hills.
HOST_AHEAD = dict(z=3000, x=26500, y=-33500)
GUEST_ON_THE_WAY = dict(z=3000, x=24000, y=-40000)
GUEST_BESIDE_HOST = dict(z=3000, x=26300, y=-33700)


@contextmanager
def outdoor_walk(ctx):
    """Both players in Riverwood, safe from the wolves and from falls."""
    with visiting(ctx, f"coc {OUTDOOR_CELL}"):
        try:
            for who in ("", "client"):
                ctx.god_mode(who, True)
            yield Walk(ctx)
        finally:
            for who in ("", "client"):
                with cleanup(ctx):
                    ctx.god_mode(who, False)


class Walk:
    def __init__(self, ctx):
        self.ctx, self.wolf = ctx, None

    def host_goes_ahead(self):
        self._stand("", HOST_AHEAD)

    def guest_goes_part_of_the_way(self):
        self._stand("client", GUEST_ON_THE_WAY)

    def guest_catches_up(self):
        self._stand("client", GUEST_BESIDE_HOST)

    def _stand(self, game, spot):
        """Moving a player by coordinates brings nobody along, unlike a door or fast travel."""
        for axis, value in spot.items():
            self.ctx.console_on(game, f"player.setpos {axis} {value}")

    def worlds(self):
        host, guest = self.ctx.worlds(live=True)
        return dict(host=host, guest=guest)

    def expect_only_host_sees_a_wolf(self):
        rows = until(self.ctx, "the host has a wolf that the guest has not loaded", self.worlds,
                     lambda row: [] if rules.unseen_by_guest(row, "Wolf") else ["no such wolf"], 20, setup=True)
        self.wolf = rules.unseen_by_guest(rows, "Wolf")[0]
        log(f"[host] wolf {self.wolf['form']:08X}, subject {self.wolf['subject']}")

    def expect_guest_sees_the_same_wolf(self):
        rows = until(self.ctx, "the guest sees the host's wolf", self.worlds,
                     lambda row: rules.shown_to_guest(row, self.wolf), 10)
        copy = rules.copies_of(rows["guest"], self.wolf["subject"])[0]
        self.ctx.name_handle("wolf", {"host": self.wolf["form"], "guest": copy})

    def expect_wolf_agrees(self, seconds=5):
        """Its place, looks and state hold together across the comparison window."""
        start = monotonic()

        def watch():
            check(self.ctx, "the guest still sees the same wolf", self.worlds(),
                  lambda row: rules.shown_to_guest(row, self.wolf))
            expectations.agreement(self.ctx, "wolf")
            return monotonic() - start

        until(self.ctx, f"the two games agree on the wolf for {seconds}s", watch,
              lambda elapsed: [] if elapsed >= seconds else ["still watching"], seconds + 10, setup=True)
