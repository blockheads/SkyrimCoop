"""The world and local maps, opened and read by either player."""
from contextlib import contextmanager

from .inventory import open_menus
from .menus import OpenMenu
from ..checks import menus as rules
from ..checks.inventory import equals, ready
from ..common import HOME_CELL, OUTDOOR_CELL, TYPED_KEYS
from ..errors import cleanup
from ..evidence import check, until

MAP = "MapMenu"
LOCAL_MAP_KEY = 0x26


@contextmanager
def riverwood(ctx):
    """The party stands outdoors, where the map can open."""
    try:
        ctx.both_go(OUTDOOR_CELL)
        yield
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


@contextmanager
def open_map(ctx, player):
    """The player opens the map from first person."""
    until(ctx, f"[{player}] takes input before opening the map", lambda: ctx.takes_input(player), ready, 10, setup=True)
    arms_hidden = enter_first_person(ctx, player)
    menu = WorldMap(ctx, player, MAP)
    try:
        ctx.open_world_map(player)  # waits for the world view and its controls
        menu.arms_hidden = arms_hidden
        yield menu
    finally:
        with cleanup(ctx):
            menu.close()


def view(ctx, player):
    return dict(camera=ctx.player_command(player, {"cmd": "camera"}).get("state"),
                first_person_hidden=ctx.menu_flags(player, MAP).get("first_person_hidden"))


def enter_first_person(ctx, player):
    camera = ctx.player_command(player, {"cmd": "camera"}).get("state")
    if check(ctx, f"[{player}] camera before the map", camera, rules.camera, setup=True):
        ctx.tap_key(player, TYPED_KEYS["f"][0])
    return until(ctx, f"[{player}] its first-person model is loaded", lambda: view(ctx, player), rules.model, 5,
                 setup=True)["first_person_hidden"]


class WorldMap(OpenMenu):
    def read(self):
        return dict(self.ctx.map_status(self.player), menus=open_menus(self.ctx, self.player))

    def show_local(self):
        self.ctx.tap_key(self.player, LOCAL_MAP_KEY)
        until(self.ctx, f"[{self.player}] the local map takes input", self.read, rules.local_map, 10)

    def show_world(self):
        self.ctx.tap_key(self.player, LOCAL_MAP_KEY)
        until(self.ctx, f"[{self.player}] the world map takes input again", self.read, rules.world_map, 10)

    def expect_arms_hidden(self):
        until(self.ctx, f"[{self.player}] the map hides the first-person arms",
              lambda: view(self.ctx, self.player)["first_person_hidden"],
              lambda hidden: equals(hidden, True, "first-person model hidden"), 5)

    def expect_first_person_back(self):
        until(self.ctx, f"[{self.player}] the first-person view returns", lambda: view(self.ctx, self.player),
              lambda row: rules.model(row, self.arms_hidden), 5)
