"""Keyboard, chat, cursor and native map actions."""
import time
from contextlib import contextmanager, nullcontext

from ..checks import Missing, dialogue, interface, markers, menus
from ..checks.interface import spoken
from ..checks.inventory import menu_state
from ..checks.session import differences
from ..common import (
    ENTER_KEY,
    PLACE_MARKER_KEY,
    QUICK_MAP_KEY,
    REMOVE_IT_BUTTON,
    SHIFT_KEY,
    TWEEN_MENU_KEY,
    TYPED_KEYS,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from .dialogue import frame, input_state
from .inventory import open_menus
from .magic import reading


@contextmanager
def _held(ctx, game, code):
    ctx.key(game, code, True)
    try:
        yield
    except BaseException:
        with cleanup(ctx):
            ctx.key(game, code, False)
        raise
    ctx.key(game, code, False)


def wait_menu(ctx, game, menu, opened, seconds):
    verb = "opens" if opened else "closes"
    return until(ctx, f"[{game or 'host'}] {menu} {verb}", lambda: open_menus(ctx, game),
                 lambda row: menu_state(row, menu, opened), seconds)


def wait_chat(ctx, game, **expected):
    return until(ctx, f"[{game or 'host'}] chat shows {expected}", lambda: ctx.chat(game),
                 lambda row: differences(row, expected, "chat "), 5)


def _map_view(ctx, game):
    return dict(ctx.map_status(game), menus=open_menus(ctx, game))


def wait_pin(ctx, game, present, placed=None, *, setup=False):
    what = "shows the party marker" if present else "has no map marker"
    row = until(ctx, f"[{game or 'host'}] {what}", lambda: ctx.map_status(game),
                lambda state: markers.pin(state, present, placed), 5, setup=setup)
    return row.get("pin")


class InterfaceActions:
    def key(ctx, instance, code, down):
        ctx.player_command(instance, {"cmd": "key", "scan": code, "down": down})

    def held_a_frame(ctx, instance):
        """A menu can miss a key released in the same frame. Keep this quiet per keystroke."""
        first, end = frame(ctx, instance), time.monotonic() + 5
        while frame(ctx, instance) <= first:
            if time.monotonic() > end:
                raise Inconclusive(f"[{instance or 'host'}] no frame after {first} while a key was held")
            time.sleep(0.005)

    def tap_key(ctx, instance, code, shift=False):
        """One dispatch through the game's keyboard path, held a frame."""
        with _held(ctx, instance, SHIFT_KEY) if shift else nullcontext():
            requested_us = time.time_ns() // 1000
            with _held(ctx, instance, code):
                ctx.held_a_frame(instance)
        if hasattr(ctx, "review_dir"):
            ctx.observe("key", requested_us=requested_us, screen="guest" if ctx.game(instance).name else "host",
                        action="tap", button=code)

    def type_text(ctx, instance, text):
        for char in text:
            code, shift = TYPED_KEYS[char.lower()] if char.isalpha() else TYPED_KEYS[char]
            ctx.tap_key(instance, code, shift or char.isupper())

    def chat(ctx, instance):
        view = ctx.session_ui(instance)
        return {key: view.get(key) for key in ("open", "draft", "lines")}

    def open_chat(ctx, instance):
        until(ctx, f"[{instance or 'host'}] takes input before chat", lambda: input_state(ctx, instance),
              dialogue.input_problems, 10, setup=True)
        ctx.tap_key(instance, ENTER_KEY)
        wait_chat(ctx, instance, open=True)

    def say(ctx, instance, text):
        ctx.open_chat(instance)
        ctx.type_text(instance, text)
        wait_chat(ctx, instance, draft=text)
        ctx.tap_key(instance, ENTER_KEY)
        wait_chat(ctx, instance, open=False)

    def chat_has(ctx, instance, name, text):
        return spoken(ctx.chat(instance)["lines"], name, text)

    def map_status(ctx, instance):
        return reading(ctx, instance, "map_status")

    def map_marker(ctx, instance):
        return ctx.map_status(instance).get("pin")

    def map_trip(ctx, cell):
        """Wait for the new cell and both installed copies before opening a map."""
        before = {game: ctx.map_status(game).get("cell") for game in ("", "client")}
        if any(type(old) is not int for old in before.values()):
            raise Inconclusive(f"missing starting cell before going to {cell}: {before}")
        ctx.console_on("", f"coc {cell}")
        for game, old in before.items():
            until(ctx, f"[{game or 'host'}] arrived in {cell} with the party",
                  lambda: dict(ctx.map_status(game), input=input_state(ctx, game)),
                  lambda row: markers.arrived(row, old), 60, setup=True)

    def map_takes_input(ctx, instance):
        try:
            return not menus.world_map(_map_view(ctx, instance))
        except Missing:
            return False

    def open_world_map(ctx, instance):
        """M opens the remembered view. Return from a remembered local view with L."""
        who = instance or "host"
        until(ctx, f"[{who}] takes input before opening the map", lambda: input_state(ctx, instance),
              dialogue.input_problems, 10, setup=True)
        ctx.tap_key(instance, QUICK_MAP_KEY)
        opened = until(ctx, f"[{who}] the map finishes opening", lambda: _map_view(ctx, instance), markers.opened, 10)
        if opened["local_map"]:
            ctx.tap_key(instance, 0x26)
        until(ctx, f"[{who}] the world map takes input", lambda: _map_view(ctx, instance), menus.world_map, 10)

    def place_map_marker(ctx, instance):
        """Place one pin at the center and keep its position across closing the map."""
        ctx.open_world_map(instance)
        ctx.move_cursor(instance, (640, 360))
        ctx.tap_key(instance, PLACE_MARKER_KEY)
        placed = wait_pin(ctx, instance, True)
        ctx.tap_key(instance, TWEEN_MENU_KEY)
        until(ctx, f"[{instance or 'host'}] the map is closed", lambda: input_state(ctx, instance),
              dialogue.input_problems, 10)
        state = check(ctx, "placed pin survives closing the map", ctx.map_status(instance),
                      lambda row: markers.pin(row, True, placed))
        return state["pin"]

    def menus(ctx, instance, *, required=False):
        """Use a live list for assertions. Older teardown and load probes tolerate gaps."""
        if required:
            names = open_menus(ctx, instance)
            if not isinstance(names, list) or any(not isinstance(name, str) for name in names):
                raise Inconclusive(f"[{instance or 'host'}] unreadable open menus")
            return set(names)
        return set((ctx.game(instance).read_status() or {}).get("menus") or [])

    def move_cursor(ctx, instance, target):
        """Steer by the observed pixel delta. Each next move starts at the last measured position."""
        who = instance or "host"

        def read():
            return (ctx.game_state(instance) or {}).get("cursor")

        try:
            position = interface.cursor(read())
        except Missing as error:
            raise Inconclusive(f"[{who}] {error}") from error
        for _ in range(5):
            dx, dy = (round(t - p) for t, p in zip(target, position))
            if max(abs(dx), abs(dy)) <= 2:
                return
            ctx.player_command(instance, {"cmd": "mouse", "dx": dx, "dy": dy})
            position = until(ctx, f"[{who}] the cursor moves", read,
                             lambda current: interface.moved(current, position), 2, setup=True)
        if any(abs(round(t - p)) > 2 for t, p in zip(target, position)):
            raise Inconclusive(f"[{who}] the cursor did not reach {target}: at {position}")

    def click(ctx, instance):
        ctx.player_command(instance, {"cmd": "mouse", "button": 0, "down": True})
        ctx.player_command(instance, {"cmd": "mouse", "button": 0, "down": False})

    def answer_marker_box(ctx, instance, button):
        ctx.move_cursor(instance, button)
        ctx.click(instance)
        wait_menu(ctx, instance, "MessageBoxMenu", False, 5)

    def remove_map_marker(ctx, instance):
        """Open the map, press P, click Remove It and close the map."""
        ctx.open_world_map(instance)
        ctx.tap_key(instance, PLACE_MARKER_KEY)
        wait_menu(ctx, instance, "MessageBoxMenu", True, 5)
        ctx.answer_marker_box(instance, REMOVE_IT_BUTTON)
        wait_pin(ctx, instance, False)
        until(ctx, f"[{instance or 'host'}] the map takes input", lambda: _map_view(ctx, instance), menus.world_map, 5)
        ctx.tap_key(instance, TWEEN_MENU_KEY)
        until(ctx, f"[{instance or 'host'}] the map is closed", lambda: input_state(ctx, instance),
              dialogue.input_problems, 10)

    def same_marker(ctx, marker, placed):
        return bool(marker and placed) and not markers.pin({"pin": marker}, True, placed)

    def compass_enemies(ctx, instance="client"):
        """Count CompassMarkerEnemy movie frames, or None while the HUD is unreadable."""
        root = "_root.HUDMovieBaseInstance"
        enemy = ctx.menu_var(instance, "HUD Menu", root + ".CompassMarkerEnemy")
        count = ctx.menu_var(instance, "HUD Menu", root + ".CompassMarkerList.length")
        if not enemy or type(count) not in (int, float) or count < 0 or not float(count).is_integer():
            return None
        frames = [ctx.menu_var(instance, "HUD Menu", f"{root}.CompassMarkerList.{i}.movie._currentframe")
                  for i in range(int(count))]
        if any(type(f) not in (int, float) for f in [enemy, *frames]):
            return None
        return {"enemies": frames.count(enemy), "markers": int(count)}

    def expect_compass_enemies(ctx, count=1, instance="client", seconds=10.0):
        return until(ctx, f"[{instance or 'host'}] the compass shows {count} enemies",
                     lambda: ctx.compass_enemies(instance), lambda row: markers.enemy_count(row, count), seconds)
