"""Players find each other on the native compass and maps."""
import json
import subprocess
from contextlib import contextmanager

from .inventory import wait_menu
from .locomotion import installed_copy
from ..checks import PLAYERS, markers
from ..common import HOME_CELL, ROOT, TAB_KEY, WINDOWS
from ..errors import cleanup
from ..evidence import check, until

LOCAL_MAP_KEY = 0x26
WORLD = "_root.WorldMap."
LOCAL = WORLD + "LocalMapMenu."
PIN = "MarkerContainer.SkyrimCoopPartyMarkers.Player"
COORDINATES = {"x": "._x", "y": "._y"}
LABEL = dict(COORDINATES, name=".textField.text", visible="._visible", text_visible=".TextClip._visible",
             text_alpha=".TextClip._alpha", field_alpha=".textField._alpha")


@contextmanager
def party_trip(ctx):
    """The two players travel together. Their maps are closed and the party is home again at the end."""
    try:
        yield PartyTrip(ctx)
    finally:
        for who in PLAYERS:
            with cleanup(ctx):
                if "MapMenu" in ctx.menus(who):
                    _close(ctx, who)
        with cleanup(ctx):
            ctx.map_trip(HOME_CELL)


class PartyTrip:
    def __init__(self, ctx):
        self.ctx = ctx
        self.place = None

    def travel(self, cell):
        self.ctx.map_trip(cell)
        self.place = cell

    def step_apart(self):
        """The guest strafes off. Both arrive on one spot, where pins overlap and a compass has no direction to show."""
        self.ctx.hold_key("guest", "d", 0.8)

    def expect_on_compass(self, seeker):
        """Facing the other player, its icon is the only party icon drawn."""
        ctx, icon = self.ctx, {}
        ctx.face(seeker, installed_copy(ctx, seeker))

        def read():
            state = ctx.map_status(seeker)
            if type(state.get("compass_start")) is not int or state.get("compass_count") != 1:
                return state
            marker = f"_root.HUDMovieBaseInstance.CompassMarkerList.{state['compass_start']}.movie"
            paths = dict(frame="._currentframe", x="._x", alpha="._alpha", scale="._xscale")
            row = {key: value(ctx, seeker, "HUD Menu", marker + suffix) for key, suffix in paths.items()}
            icon.clear()
            icon.update({marker + path: row[key] for key, path in paths.items()})
            return dict(state, **row)

        until(ctx, f"[{seeker}] the other player's compass icon is drawn", read, markers.compass, 5)
        evidence(ctx, seeker, f"compass-{self.place}", "HUD Menu", icon)

    @contextmanager
    def world_map(self, seeker):
        ctx = self.ctx
        state = check(ctx, f"[{seeker}] installed party member", ctx.map_status(seeker), markers.party_player)
        ctx.open_world_map(seeker)
        ctx.move_cursor(seeker, (1050, 100))  # off the pin: its name has to show without pointing at it
        yield PartyMap(ctx, seeker, state["players"][0], self.place)
        _close(ctx, seeker)


class PartyMap:
    """One player's open map, with the other player's pin on it."""

    def __init__(self, ctx, seeker, friend, place):
        self.ctx, self.seeker, self.friend, self.place = ctx, seeker, friend, place
        self.pin = PIN + str(friend["id"])

    def expect_friend_named(self):
        _label(self.ctx, self.seeker, self.friend["name"], WORLD + self.pin, f"world-map-{self.place}", local=False)

    def expect_pin_follows(self, friend):
        """The friend strafes while this map stays open."""
        ctx, pin = self.ctx, WORLD + self.pin
        before = _coordinates(ctx, self.seeker, pin)
        ctx.hold_key(friend, "d", 0.6)
        until(ctx, f"[{self.seeker}] the party pin follows its moving player while the map stays open",
              lambda: dict(before=before, after=_coordinates(ctx, self.seeker, pin)), markers.followed, 5)

    def expect_friend_named_on_local_map(self):
        """L shows the local map, and L again the world map."""
        ctx = self.ctx
        ctx.tap_key(self.seeker, LOCAL_MAP_KEY)
        until(ctx, "the local map finishes fading in", lambda: _fade(ctx, self.seeker), markers.local_ready, 5)
        _label(ctx, self.seeker, self.friend["name"], LOCAL + "IconDisplay." + self.pin, f"local-map-{self.place}",
               local=True)
        ctx.tap_key(self.seeker, LOCAL_MAP_KEY)


def _coordinates(ctx, game, marker):
    return {key: value(ctx, game, "MapMenu", marker + path) for key, path in COORDINATES.items()}


def _fade(ctx, game):
    return dict(ready=ctx.map_status(game).get("local_map_ready"), alpha=value(ctx, game, "MapMenu", LOCAL + "_alpha"),
                parent_alpha=value(ctx, game, "MapMenu", LOCAL + "_parent._alpha"))


def _label(ctx, game, name, marker, label, *, local):
    root = LOCAL + "IconDisplay." if local else WORLD
    paths = {key: marker + path for key, path in LABEL.items()}
    extra = [LOCAL + "_alpha", LOCAL + "_parent._alpha"] if local else [WORLD + "MarkerContainer._visible"]
    paths.update({path: path for path in [root + "MapWidth", root + "MapHeight", *extra]})
    captured = {}

    def read():
        captured.clear()
        captured.update({path: value(ctx, game, "MapMenu", path) for path in paths.values()})
        return {key: captured[path] for key, path in paths.items()}

    try:
        return until(ctx, f"[{game}] {label} shows {name}", read, lambda row: markers.named(row, name), 5)
    finally:
        with cleanup(ctx):
            evidence(ctx, game, label, "MapMenu", captured)


def _close(ctx, game):
    ctx.tap_key(game, TAB_KEY)
    wait_menu(ctx, game, "MapMenu", False, 5)


def value(ctx, game, menu, path):
    return ctx.menu_var(game, menu, path)


def evidence(ctx, game, label, menu, paths):
    """Keep the sampled Scaleform values with the existing screenshot."""
    folder = ROOT / "build/marker-evidence/native"
    folder.mkdir(parents=True, exist_ok=True)
    stem = folder / f"{label}-{game}"
    stem.with_suffix(".json").write_text(json.dumps(paths, indent=2))
    if not WINDOWS:
        width, height = ctx.window(_game=game)
        subprocess.run(["import", "-display", ctx.game(game).display, "-window", "root",
                        "-crop", f"{width}x{height}+4+30", "+repage", str(stem.with_suffix(".png"))], check=True, timeout=10)
