"""Per-game paths, display and persistent RPC connections."""
import contextlib
import json
import os
import socket
import threading
import time
from pathlib import Path
from .common import (
    PREFIX_STEM,
    GAME,
    PAIR,
    TEST_HOME,
    WINDOWS,
)
from .controls import Controls
from .errors import TestFailure
from .pairs import first_display, label, tracy_port

FREE_ENV = "COOP_HARNESS_FREE"  # set: drive the games without holding the duo (a deliberate bypass)
# Harness commands that only read or trace: any process may send them (the diagnostics: look, desync, world-diff).
READ_COMMANDS = frozenset("""act_state actor_pools anim_trace body_trace camera change_log clipboard combat_targets
    clock container_items controller counters dialogue dialogue_trace engine_events faction_rank form form_known form_save
    gait global graph_bool graph_bools graph_machines graph_state hud_messages info_conditions info_responses
    info_said input_state is_current_package item_count item_stacks judged_line knowledge log_trail menu_var npc_templates objects
    papyrus_result path_probe perf pickup_status player_record quest quest_fragments question ray recipe records ref_enabled
    reference_effects relationship_rank scheduled screen script_stacks script_state script_var skill stack_extras status
    story_trace surroundings terrain terrain_result trainings ui_element world_clock world_state""".split())
# Reads that write when given this field.
WRITES_WITH = {"info_said": "said", "script_var": "value", "trainings": "set"}
FRONTS = set()  # the sanctioned ways in running in this process (coop_test.py's CLI)
# together's "frame" sync: a thread's first input command waits for this moment (time.monotonic()) in its game.
SCHEDULE = threading.local()
SCHEDULABLE = frozenset({"input", "key", "mouse", "char"})
_RPC_LOCKS, _RPC_LOCKS_GUARD = {}, threading.Lock()


def player_loaded(status):
    """A loaded solo game has the actor too. Its session ID is zero."""
    player = status.get("player")
    seat = status.get("player_id")
    return (status.get("session", {}).get("world_ready") is True and type(seat) is int and seat >= 0
            and isinstance(player, dict) and player.get("has_3d") is True)


def playing_as(status, *, guest):
    return (player_loaded(status) and status["session"].get("state") == "ready"
            and status.get("line", {}).get("online") is True
            and (status["player_id"] > 1 if guest else status["player_id"] == 1))


def main_menu_ready(status):
    menus = status.get("menus")
    return (isinstance(menus, list) and "Main Menu" in menus and "Loading Menu" not in menus
            and status.get("session", {}).get("world_ready") is False and status.get("player") is None
            and type(status.get("player_id")) is int and status["player_id"] == 0)


def between_visits(status):
    """The old connection can close before Skyrim restores the solo game or returns to the menu."""
    menus = status.get("menus")
    return (status.get("session", {}).get("active") is False and status.get("line", {}).get("online") is False
            and status.get("player_id") == 0 and isinstance(menus, list) and "Loading Menu" not in menus
            and (main_menu_ready(status) if "Main Menu" in menus else player_loaded(status)))


def _rpc_lock(connections):
    """One request at a time on a connection: together's lanes may share a game."""
    with _RPC_LOCKS_GUARD:
        return _RPC_LOCKS.setdefault(id(connections), threading.Lock())


def check_duo_held(request):
    """Refuses a command that drives the games unless this process holds the duo or came in by coop_test.py
    (docs/design/repro-mcp.md, Robustness): a bare Session in a scratch script goes through the MCP instead."""
    command = request.get("cmd")
    if FRONTS or os.environ.get(FREE_ENV) or (command in READ_COMMANDS and WRITES_WITH.get(command) not in request):
        return
    from .actions.repro import duo_home
    if WINDOWS:  # no shared queue: only another process's live hold refuses (repro.windows_holder)
        from .actions.repro import windows_refuse_other
        return windows_refuse_other(duo_home(), command)
    from . import duo_lock  # a module, not names: mcp_reload keeps a running server's, which may predate the cap
    # Pair 1 as an older running server's module takes it (mcp_reload keeps that module).
    if not duo_lock.holds_duo(duo_home(), **({} if PAIR == 1 else {"pair": PAIR})):
        raise TestFailure(f"{request.get('cmd')}: this process holds no {label(PAIR)}. Drive the games through the skyrim-coop MCP "
                          f"(extend it if it lacks something), coop_test.py, or `scripts/duo.py run -- <command>`; "
                          f"{FREE_ENV}=1 bypasses on purpose. A hold ends at duo_stop, or after {getattr(duo_lock, 'CAP_MINUTES', 15):.0f} min held while others wait "
                          "(duo_start queues again)")


def known_folder(guid):
    """A Windows known folder's path (SHGetKnownFolderPath: Documents may be moved, to OneDrive say)."""
    import ctypes
    import uuid
    from ctypes import wintypes
    folder_id = (ctypes.c_byte * 16).from_buffer_copy(uuid.UUID(guid).bytes_le)
    path = ctypes.c_wchar_p()
    ctypes.windll.shell32.SHGetKnownFolderPath(folder_id, wintypes.DWORD(0), None, ctypes.byref(path))
    try:
        return Path(path.value)
    finally:
        ctypes.windll.ole32.CoTaskMemFree(path)


DOCUMENTS = "FDD39AD0-238F-46AF-ADB4-6C85480369C7"
LOCAL_APP_DATA = "F1B32785-6FBA-4FCF-9D55-7B8E7F157091"


class Game:
    def __init__(self, name, *, install=GAME, prefix=None, display=None):
        self.name = name
        self.controls = Controls(name)
        self.install = install
        self.prefix = prefix or TEST_HOME / f"{PREFIX_STEM}-{name or 'host'}"
        self.control = install / "Data/SKSE/Plugins" / ("SkyrimCoopHotReload" + (f"-{name}" if name else ""))
        if WINDOWS:  # the user's own, shared by both games: Skyrim takes it from the Documents known folder
            self.my_games = known_folder(DOCUMENTS) / "My Games/Skyrim Special Edition"
        else:
            self.my_games = self.prefix / "pfx/drive_c/users/steamuser/Documents/My Games/Skyrim Special Edition"
        base = int(os.environ.get("COOP_DISPLAY", f":{first_display(PAIR)}").lstrip(":"))
        self.display = display or f":{base + bool(name)}"
        self.tracy_port = tracy_port(PAIR, name)  # TRACY_PORT: where `profile` captures it (sync/core/Profile.h)
        self.rpc_connections = {}
        self.held_buttons = set()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        for _, sock, stream in self.rpc_connections.values():
            with contextlib.suppress(OSError):
                stream.close()
            with contextlib.suppress(OSError):
                sock.close()
        self.rpc_connections.clear()

    def rpc(self, request, timeout=3.0):
        """Sends one request to the game; returns the decoded response, or None. Under together's "frame" sync the
        thread's first input command runs in the game's frame at the shared moment (`scheduled_rpc`)."""
        if request.get("cmd") in SCHEDULABLE and getattr(SCHEDULE, "at", None) is not None:
            return self.scheduled_rpc(request, timeout)
        with _rpc_lock(self.rpc_connections):
            reply = self._rpc(request, timeout)
        self.controls.reply(request, reply)
        return reply

    def clock_offset(self):
        """The game's steady clock (ms) minus time.monotonic() (ms), from one round trip's midpoint."""
        sent = time.monotonic()
        reply = self.rpc({"cmd": "clock"}) or {}
        if not reply.get("ok"):
            raise TestFailure(f"[{self.name or 'host'}] no clock: {reply}")
        return reply["now_ms"] - (sent + time.monotonic()) * 500.0

    def scheduled_rpc(self, request, timeout=3.0):
        """Queues `request` for SCHEDULE.at in the game, waits until it ran there and returns its result; the frame it
        ran in goes to SCHEDULE.landed."""
        at, SCHEDULE.at = SCHEDULE.at, None
        offset = (getattr(SCHEDULE, "offsets", None) or {}).get(self.name)
        queued = self.rpc({**request, "at": (self.clock_offset() if offset is None else offset) + at * 1000.0}, timeout) or {}
        if not queued.get("queued"):
            return queued
        deadline = time.monotonic() + max(timeout, at - time.monotonic() + timeout)
        while time.monotonic() < deadline:
            done = self.rpc({"cmd": "scheduled", "id": queued["queued"]}) or {}
            if done.get("done"):
                SCHEDULE.landed = {"game": self.name or "host", "frame": done["frame"], "late_ms": round(done["late_ms"], 2)}
                # The poll is a read. Its result belongs to the original input, already counted on submission.
                result = done["result"]
                if "harness" in queued and isinstance(result, dict):
                    return {**result, "harness": queued["harness"]}
                return result
        return None

    def _rpc(self, request, timeout):
        check_duo_held(request)
        key = str(self.control)
        try:
            info = json.loads((self.control / "rpc.json").read_text())
        except (OSError, ValueError):
            return None
        connection = self.rpc_connections.get(key)
        if connection and connection[0] != (info.get("pid"), info.get("port")):
            with contextlib.suppress(OSError):
                connection[2].close()
                connection[1].close()
            connection = None
        try:
            if not connection:
                sock = socket.create_connection((info.get("address", "127.0.0.1"), info["port"]), timeout=1.0)
                connection = self.rpc_connections[key] = [(info.get("pid"), info.get("port")), sock, sock.makefile("rb")]
            connection[1].settimeout(timeout)
            connection[1].sendall((json.dumps(request) + "\n").encode())
            line = connection[2].readline()
            if not line:
                raise OSError("closed")
            return json.loads(line)
        except (OSError, ValueError, KeyError):
            if connection:
                with contextlib.suppress(OSError):
                    connection[2].close()
                    connection[1].close()
            self.rpc_connections.pop(key, None)
            return None

    def read_status(self, *, live=False):
        response = self.rpc({"cmd": "status"})
        if response and response.get("ok"):
            # The local harness returns the heartbeat directly. The full harness wraps it in "status".
            return response.get("status", response)
        if live:
            return None
        try:
            status = json.loads((self.control / "status.json").read_text())
        except (OSError, ValueError):
            return None
        heartbeat = status.get("heartbeat_ms", 0) if isinstance(status, dict) else 0
        if not isinstance(heartbeat, (int, float)) or abs(time.time() * 1000 - heartbeat) > 3000:
            return None  # stale file from an earlier game process
        return status
