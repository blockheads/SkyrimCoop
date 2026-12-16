"""The party's one custom map marker, placed and removed on the real map."""
from contextlib import contextmanager

from .interface import wait_pin
from ..checks.pickup import PLAYERS
from ..common import HOME_CELL, LEAVE_IT_BUTTON, OUTDOOR_CELL
from ..errors import cleanup


@contextmanager
def shared_map_pin(ctx):
    """Riverwood, whose map takes a marker. The party comes home with none left."""
    pin = MapPin(ctx)
    try:
        ctx.map_trip(OUTDOOR_CELL)
        yield pin
    finally:
        for who in PLAYERS:
            with cleanup(ctx):
                pin.clear(who)
        with cleanup(ctx):
            ctx.map_trip(HOME_CELL)


class MapPin:
    def __init__(self, ctx):
        self.ctx = ctx
        self.placed = None

    def start_without_one(self):
        for who in PLAYERS:
            self.clear(who)

    def place(self, who):
        self.placed = self.ctx.place_map_marker(who)

    def remove(self, who):
        self.ctx.remove_map_marker(who)

    def expect_shown(self, who):
        wait_pin(self.ctx, who, True, self.placed)

    def expect_gone(self, who):
        wait_pin(self.ctx, who, False)

    def clear(self, who):
        """Staging only: a box left by a failed removal is answered, then the marker goes without the map."""
        ctx = self.ctx
        if "MessageBoxMenu" in ctx.menus(who):
            ctx.answer_marker_box(who, LEAVE_IT_BUTTON)
        ctx.player_command(who, {"cmd": "clear_map_marker"})
        wait_pin(ctx, who, False, setup=True)
