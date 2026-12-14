"""Players find each other on the native compass and maps."""
import json
import subprocess

from ..actions.interface import wait_menu
from ..checks import markers
from ..common import HOME_CELL, INN, OUTDOOR_CELL, ROOT, TAB_KEY, WINDOWS
from ..errors import cleanup
from ..evidence import check, until

WORLD = "_root.WorldMap."
LOCAL = WORLD + "LocalMapMenu."
PIN = "MarkerContainer.SkyrimCoopPartyMarkers.Player"
COORDINATES = {"x": "._x", "y": "._y"}
LABEL = dict(COORDINATES, name=".textField.text", visible="._visible", text_visible=".TextClip._visible",
             text_alpha=".TextClip._alpha", field_alpha=".textField._alpha")


def compass(ctx):
    for game in ("", "client"):
        icon = {}

        def read():
            state = ctx.map_status(game)
            if type(state.get("compass_start")) is not int or state.get("compass_count") != 1:
                return state
            marker = f"_root.HUDMovieBaseInstance.CompassMarkerList.{state['compass_start']}.movie"
            paths = dict(frame="._currentframe", x="._x", alpha="._alpha", scale="._xscale")
            row = {key: value(ctx, game, "HUD Menu", marker + suffix) for key, suffix in paths.items()}
            icon.clear()
            icon.update({marker + path: row[key] for key, path in paths.items()})
            return dict(state, **row)

        until(ctx, f"[{game or 'host'}] the other player's compass icon is drawn", read, markers.compass, 5)
        evidence(ctx, game, "compass", "HUD Menu", icon)


def world_map(ctx):
    """Follow the other player's name on both maps outside and in the inn."""
    try:
        ctx.map_trip(OUTDOOR_CELL)
        ctx.hold_key("client", "d", 0.8)
        for game in ("", "client"):
            _find_player(ctx, game, moving=True)
        ctx.map_trip(INN)
        for game in ("", "client"):
            _find_player(ctx, game, moving=False)
    finally:
        for game in ("", "client"):
            with cleanup(ctx):
                if "MapMenu" in ctx.menus(game):
                    _close(ctx, game)
        with cleanup(ctx):
            ctx.map_trip(HOME_CELL)


def _find_player(ctx, game, *, moving):
    state = check(ctx, f"[{game or 'host'}] installed party member", ctx.map_status(game), markers.party_player)
    player = state["players"][0]
    suffix = "" if moving else "-interior"
    ctx.open_world_map(game)
    ctx.move_cursor(game, (1050, 100))
    marker = WORLD + PIN + str(player["id"])
    before = _label(ctx, game, player["name"], marker, "world-map" + suffix, local=False)
    if moving:
        ctx.hold_key("" if game else "client", "d", 0.6)
        until(ctx, "the party pin follows its moving player while the map stays open",
              lambda: dict(before=before, after=_coordinates(ctx, game, marker)), markers.followed, 5)

    ctx.tap_key(game, 0x26)
    until(ctx, "the local map finishes fading in", lambda: _fade(ctx, game), markers.local_ready, 5)
    local = LOCAL + "IconDisplay." + PIN + str(player["id"])
    _label(ctx, game, player["name"], local, "local-map" + suffix, local=True)
    ctx.tap_key(game, 0x26)
    _close(ctx, game)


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
        return until(ctx, f"[{game or 'host'}] {label} shows {name}", read, lambda row: markers.named(row, name), 5)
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
    stem = folder / f"{label}-{game or 'host'}"
    stem.with_suffix(".json").write_text(json.dumps(paths, indent=2))
    if not WINDOWS:
        subprocess.run(["import", "-display", ctx.game(game).display, "-window", "root",
                        "-crop", "1280x720+4+30", "+repage", str(stem.with_suffix(".png"))], check=True, timeout=10)
