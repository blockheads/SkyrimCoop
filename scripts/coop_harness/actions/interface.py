"""Actions for the co-op harness."""
import time
from ..common import (
    ENTER_KEY,
    PLACE_MARKER_KEY,
    QUICK_MAP_KEY,
    REMOVE_IT_BUTTON,
    SHIFT_KEY,
    TWEEN_MENU_KEY,
    TYPED_KEYS,
)
from ..comparisons import distance


def spoken(lines, name, text):
    return any(not line["system"] and not line["perished"] and line["speaker"] == f"{name}:" and line["text"] == text
               for line in lines)


class InterfaceActions:
    def key(ctx, instance, code, down):
        ctx.player_command(instance, {"cmd": "key", "scan": code, "down": down})


    def held_a_frame(ctx, instance):
        """Waits until the game draws a frame: a key let go in the frame it went down is never taken by a menu's movie
        (the RaceSex menu's list missed such an Up)."""
        frame, end = ctx.game_frame(instance), time.monotonic() + 5
        while ctx.game_frame(instance) <= frame:  # quiet: one per keystroke
            if time.monotonic() > end:
                raise ctx.failure(f"[{instance or 'host'}] the game drew no frame while a key was held")
            time.sleep(0.005)


    def tap_key(ctx, instance, code, shift=False):
        """A key pressed and let go, as the keyboard sends it (through the game's input dispatch), held a frame."""
        if shift:
            ctx.key(instance, SHIFT_KEY, True)
        requested_us = time.time_ns() // 1000
        ctx.key(instance, code, True)
        ctx.held_a_frame(instance)
        ctx.key(instance, code, False)
        if shift:
            ctx.key(instance, SHIFT_KEY, False)
        if hasattr(ctx, "review_dir"):
            ctx.observe("key", requested_us=requested_us, screen="guest" if ctx.game(instance).name else "host",
                        action="tap", button=code)


    def type_text(ctx, instance, text):
        for char in text:
            code, shift = TYPED_KEYS[char.lower()] if char.isalpha() else TYPED_KEYS[char]
            ctx.tap_key(instance, code, shift or char.isupper())


    def chat(ctx, instance):
        view = ctx.session_ui(instance)
        return dict(open=view["open"], draft=view["draft"], lines=view["lines"])


    def open_chat(ctx, instance):
        """The player opens the chat line with Enter, once the game takes input (as a player waits)."""
        ctx.wait_for(f"[{instance or 'host'}] the game takes input", lambda: ctx.takes_input(instance), 10)
        ctx.tap_key(instance, ENTER_KEY)
        ctx.wait_for(f"[{instance or 'host'}] the chat line is open", lambda: ctx.chat(instance).get("open"), 5)


    def say(ctx, instance, text):
        """The player types a line into the chat and sends it with Enter."""
        ctx.open_chat(instance)
        ctx.type_text(instance, text)
        ctx.wait_for(f"[{instance or 'host'}] the chat line reads {text!r}", lambda: ctx.chat(instance).get("draft") == text, 5)
        ctx.tap_key(instance, ENTER_KEY)
        ctx.wait_for(f"[{instance or 'host'}] the chat line is closed", lambda: not ctx.chat(instance).get("open"), 5)


    def chat_has(ctx, instance, name, text):
        return spoken(ctx.chat(instance)["lines"], name, text)


    def map_status(ctx, instance):
        return ctx.player_command(instance, {"cmd": "map_status"})


    def map_marker(ctx, instance):
        return ctx.map_status(instance).get("pin")


    def map_trip(ctx, cell):
        """Wait for the new cell and both installed player copies before opening a map."""
        before = {game: ctx.map_status(game).get("cell") for game in ("", "client")}
        ctx.console_on("", f"coc {cell}")
        for game, old in before.items():
            def arrived(game=game, old=old):
                state = ctx.map_status(game)
                return state.get("cell") not in (None, old) and state["players"] and ctx.takes_input(game)
            ctx.wait_for(f"[{game or 'host'}] arrived in {cell} with the party", arrived, 60)


    def map_takes_input(ctx, instance):
        """The map is open and ready (MapMenu's controlsReady), and nothing covers it (its fade-in)."""
        _game = ctx.game(instance)
        status = _game.read_status() or {}
        return ctx.map_status(instance)["map_ready"] and set(status.get("menus") or []) <= {"HUD Menu", "MapMenu", "Cursor Menu"}


    def open_world_map(ctx, instance):
        """M opens the remembered view; L returns a remembered local view to the world map."""
        ctx.wait_for(f"[{instance or 'host'}] the game takes input", lambda: ctx.takes_input(instance), 10)
        ctx.tap_key(instance, QUICK_MAP_KEY)
        def ready():
            if "MapMenu" not in ctx.menus(instance) or ctx.menus(instance) - {"HUD Menu", "MapMenu", "Cursor Menu"}:
                return False
            state = ctx.map_status(instance)
            return state["local_map_ready"] if state["local_map"] else ctx.map_takes_input(instance)
        ctx.wait_for(f"[{instance or 'host'}] the map finishes opening", ready, 10)
        if ctx.map_status(instance)["local_map"]:
            ctx.tap_key(instance, 0x26)
        ctx.wait_for(f"[{instance or 'host'}] the world map takes input", lambda: ctx.map_takes_input(instance), 10)


    def place_map_marker(ctx, instance):
        """The player opens the map (M), places a marker where it is centred (P) and closes it (Tab)."""
        who = f"[{instance or 'host'}]"
        ctx.open_world_map(instance)
        ctx.move_cursor(instance, (640, 360))
        ctx.tap_key(instance, PLACE_MARKER_KEY)
        ctx.wait_for(f"{who} its marker is on the map", lambda: ctx.map_marker(instance), 5)
        ctx.tap_key(instance, TWEEN_MENU_KEY)
        ctx.wait_for(f"{who} the map is closed", lambda: ctx.takes_input(instance), 10)
        return ctx.map_marker(instance)


    def menus(ctx, instance):
        _game = ctx.game(instance)
        return set((_game.read_status() or {}).get("menus") or [])


    def move_cursor(ctx, instance, target):
        """The player moves the mouse until the menu cursor is on target (window pixels)."""
        who = f"[{instance or 'host'}]"
        for _ in range(5):
            position = ctx.game_state(instance).get("cursor")
            if not position:
                raise ctx.failure(f"{who} no menu cursor")
            delta = (round(target[0] - position[0]), round(target[1] - position[1]))
            if max(abs(delta[0]), abs(delta[1])) <= 2:
                return
            ctx.player_command(instance, {"cmd": "mouse", "dx": delta[0], "dy": delta[1]})
            ctx.wait_for(f"{who} the cursor moves", lambda: ctx.game_state(instance).get("cursor") != position, 2)
        raise ctx.failure(f"{who} the cursor did not reach {target}: at {ctx.game_state(instance).get('cursor')}")


    def click(ctx, instance):
        ctx.player_command(instance, {"cmd": "mouse", "button": 0, "down": True})
        ctx.player_command(instance, {"cmd": "mouse", "button": 0, "down": False})


    def answer_marker_box(ctx, instance, button):
        """The player clicks a button of the "move or remove" box."""
        ctx.move_cursor(instance, button)
        ctx.click(instance)
        ctx.wait_for(f"[{instance or 'host'}] the box is closed", lambda: "MessageBoxMenu" not in ctx.menus(instance), 5)


    def remove_map_marker(ctx, instance):
        """The player opens the map (M), presses P on its marker and clicks "Remove It", then closes the map."""
        who = f"[{instance or 'host'}]"
        ctx.open_world_map(instance)
        ctx.tap_key(instance, PLACE_MARKER_KEY)
        ctx.wait_for(f"{who} asks to move or remove the marker", lambda: "MessageBoxMenu" in ctx.menus(instance), 5)
        ctx.answer_marker_box(instance, REMOVE_IT_BUTTON)
        ctx.wait_for(f"{who} its marker is gone", lambda: not ctx.map_marker(instance), 5)
        ctx.wait_for(f"{who} the map takes input", lambda: ctx.map_takes_input(instance), 5)
        ctx.tap_key(instance, TWEEN_MENU_KEY)
        ctx.wait_for(f"{who} the map is closed", lambda: ctx.takes_input(instance), 10)


    def same_marker(ctx, marker, placed):
        return bool(marker) and marker["world"] == placed["world"] and distance(marker["position"], placed["position"]) < 2



    def compass_enemies(ctx, instance="client"):
        """The red enemy markers a game's compass draws: its CompassMarkerList entries on the HUD's enemy frame
        (HUDMenu.as CompassMarkerEnemy; the engine's list is PlayerCharacter 41240, docs/re/systems/compass.md).
        {enemies, markers}, or None while the HUD's compass is not readable."""
        root = "_root.HUDMovieBaseInstance"
        enemy = ctx.menu_var(instance, "HUD Menu", root + ".CompassMarkerEnemy")
        markers = ctx.menu_var(instance, "HUD Menu", root + ".CompassMarkerList.length")
        if not enemy or markers is None:
            return None
        frames = [ctx.menu_var(instance, "HUD Menu", f"{root}.CompassMarkerList.{i}.movie._currentframe")
                  for i in range(int(markers))]
        if any(frame is None for frame in frames):
            return None
        return {"enemies": sum(1 for frame in frames if frame == enemy), "markers": int(markers)}

    def expect_compass_enemies(ctx, count=1, instance="client", seconds=10.0):
        """A game's compass draws `count` enemy markers within `seconds` (compass_enemies); an unreadable HUD fails."""
        tag = instance or "host"
        seen = {}
        def read():
            seen["sample"] = ctx.compass_enemies(instance)
            return seen["sample"] is not None and seen["sample"]["enemies"] == count
        try:
            ctx.wait_for(f"[{tag}] the compass shows {count} enemies", read, seconds)
        except Exception:
            raise ctx.failure(f"[{tag}] the compass shows {seen.get('sample')}, expected {count} enemies") from None
        return seen["sample"]
