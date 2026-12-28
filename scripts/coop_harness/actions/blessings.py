"""A timed blessing on each player, followed against its game's clock."""
from contextlib import contextmanager
from time import monotonic

from .magic import status
from .physics import pressing
from ..checks import PLAYERS, actors, Missing, travel
from ..checks.travel import BLESSING
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, until
from ..pace import played
from ..utilities import log


@contextmanager
def blessed_players(ctx):
    """Both players start with a fresh blessing and lose it at the end."""
    blessings = Blessings(ctx)
    cast = []
    try:
        for who in PLAYERS:
            check(ctx, f"[{who}] starts without the blessing", blessings.timer(who),
                  lambda row: travel.blessing_active(row, False), setup=True)
            cast.append(who)
            ctx.console_on(who, f"player.cast {BLESSING:X} player left")
            until(ctx, f"[{who}] is blessed", lambda: blessings.timer(who), travel.blessing_active, 5, setup=True)
        yield blessings
    finally:
        for who in reversed(cast):
            with cleanup(ctx):
                ctx.console_on(who, f"player.dispel {BLESSING:X}")
                until(ctx, f"[{who}] blessing is gone", lambda: blessings.timer(who),
                      lambda row: travel.blessing_active(row, False), 5)


class Blessings:
    def __init__(self, ctx):
        self.ctx = ctx

    def timer(self, who):
        with observing(f"[{who}] blessing timer"):
            return {who: travel.timer(status(self.ctx, who))}

    def read(self):
        """Each blessing and its game's clock from one frame a game, with the guest's position in its own."""
        frames = {who: status(self.ctx, who) for who in PLAYERS}
        with observing("the blessing timers"):
            pair = {who: travel.timer(frame) for who, frame in frames.items()}
        if None in pair.values():
            check(self.ctx, "both blessings remain active", pair, travel.blessing_active)
        return pair, (frames["guest"].get("player") or {}).get("position")

    def timers(self):
        return self.read()[0]

    def start_timing(self):
        self.before, self.started = self.timers(), monotonic()

    def guest_walks(self):
        ctx = self.ctx
        start = until(ctx, "the guest is on the floor", lambda: ctx.my_position("guest"), actors.positioned, 5,
                      setup=True)

        def walk():
            now, position = self.read()
            return dict(start=start, position=position, before=self.before, now=now)

        with pressing(ctx, "guest", "forward"):
            until(ctx, "the guest walks with its blessing", walk, travel.walking, 5)

    def expect_aged_with_play(self):
        self.expect_aged("while playing")

    def expect_aged_by_wait(self, hours):
        self.expect_aged(f"over the {hours}-hour wait", wait_hours=hours)

    def expect_aged(self, phase, **action):
        row = dict(before=self.before, after=self.timers(), wall=monotonic() - self.started, **action)
        with observing(f"blessing timers {phase}"):
            summary, problems = travel.timer_deltas(**row)
        check(self.ctx, f"the blessings age with each game's clock {phase}", row, lambda _: problems)
        log(f"Blessings {phase}: {summary}")

    def expect_still_between_hours(self):
        """Each step of the wait starts a new interval. Nothing may move within one."""
        first = None

        def read():
            nonlocal first
            try:
                pair = self.timers()
                running = travel.countdown(pair)
            except (Inconclusive, Missing):
                first = None
                raise
            if running:
                first = None
                return dict(after=pair, elapsed=0)
            now = played()
            if not first or any(first[0][who]["remaining"] != pair[who]["remaining"] for who in PLAYERS):
                first = pair, now
                return dict(after=pair, elapsed=0)
            row = dict(before=first[0], after=pair, elapsed=now - first[1])
            check(self.ctx, "the blessings stay still within one step of the wait", row, travel.paused)
            return row

        until(self.ctx, "both clocks and blessings stay still between steps of the wait", read, travel.still, 4)
