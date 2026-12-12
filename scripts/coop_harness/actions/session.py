"""Actions for the co-op harness."""
import argparse
import contextlib
import os
import subprocess
import sys
import uuid
from ..common import BOOT_TIMEOUT, CLIENT_NETNS, MOD_PLUGINS, PEER, PEER_BUILD, WINDOWS, WORLD_TIMEOUT
from ..game import LOCAL_APP_DATA, between_visits, known_folder, main_menu_ready
from ..utilities import atomic_write


def _returned_guest(ctx):
    status = ctx.guest.read_status() or {}
    return status if between_visits(status) else None


class SessionActions:
    def rejoin_client(ctx):
        """The client joins the host's running session again, leaving it first if it is still in it."""
        if ctx.game_state("client").get("online"):
            ctx.disconnect_client()
        status = ctx.wait_for("[guest] ready to rejoin", lambda: _returned_guest(ctx), 120)
        if main_menu_ready(status):
            ctx.joins_with_world("rejoins from the main menu")
            return
        ctx.start_session(f"join {ctx.session_port()}", _game=ctx.guest)
        ctx.wait_for("Each game shows the other player again", ctx.both_see_each_other, 30, _game=ctx.guest)


    def guest_leaves_to_main_menu(ctx):
        """Leave first. A visit from a loaded game restores it, so use System > Quit from there."""
        ctx.player_command("client", {"cmd": "leave_session"})
        status = ctx.wait_for("[guest] finishes leaving", lambda: _returned_guest(ctx), 120)
        if not main_menu_ready(status):
            ctx.wait_for("[guest] solo game takes input", lambda: ctx.takes_input("client"), 30)
            ctx.quit_to_main_menu("client")
            ctx.wait_for("[guest] ready at the main menu", lambda: main_menu_ready(ctx.guest.read_status() or {}), 30)
        ctx.wait_for("[host] keeps hosting without the departed guest",
                     lambda: (host := ctx.game_state("")).get("hosting") is True and host.get("players") == [], 15)


    def quit_to_main_menu(ctx, instance):
        """That game quits through its native menu (System > Quit > Main Menu)."""
        from ..scenarios.v1 import quit_to_menu
        quit_to_menu(ctx, "" if instance in ("", "host") else "client")


    def party_panel_lists_the_other(ctx, when):
        """Each game's party panel shows the other player, with its character's health: the client's
        lists the host (as the host), the host's lists the client."""
        def panel(instance):
            return ctx.game_state(instance).get("party_panel")
        for instance, host in (("client", True), ("", False)):
            ctx.wait_for(f"[{instance or 'host'}] the party panel lists the {'host' if host else 'client'} {when}",
                     lambda: (rows := panel(instance)) is not None and len(rows) == 1 and rows[0]["host"] == host
                     and rows[0]["health"] >= 0, 10)


    def party_panel_shows_level(ctx, instance, level, when):
        """The game's party panel shows the other player at aLevel."""
        ctx.wait_for(f"[{instance or 'host'}] the party panel shows the other player at level {level} {when}",
                 lambda: (rows := ctx.game_state(instance).get("party_panel")) and len(rows) == 1 and rows[0]["level"] == level, 5)


    def join_status(ctx, instance):
        """The game's last attempt to join: {"state", "reason", "message", "details"}."""
        return ctx.game_state(instance).get("join") or {}


    def system_chat(ctx, instance):
        """The system lines (session events) the game's chat received."""
        return [line["text"] for line in (ctx.game_state(instance).get("chat") or {}).get("lines", []) if line["system"]]


    def peer_namespace(ctx):
        """The prefix that runs a command where the host's game runs: the duo's user puts both games in CLIENT_NETNS,
        whose loopback is its own. setpriv execs as this user (sudo -u would fork and keep a SIGTERM from the peer)."""
        if WINDOWS or not ctx.instance_user(_game=ctx.host):
            return []
        ctx.ensure_client_netns()
        return ["sudo", "-n", "ip", "netns", "exec", CLIENT_NETNS,
                "setpriv", f"--reuid={os.getuid()}", f"--regid={os.getgid()}", "--init-groups", "--"]


    def free_port(ctx):
        """A UDP port free where the peer will listen (dual stack, as Net::Server binds)."""
        probe = "import socket; s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM); s.bind(('::', 0)); print(s.getsockname()[1])"
        return int(subprocess.run([*ctx.peer_namespace(), sys.executable, "-c", probe], capture_output=True, text=True,
                                  check=True).stdout)


    def run_peer(ctx, *args):
        if not PEER.exists():
            raise ctx.failure(f"{PEER} missing: {PEER_BUILD}")
        return [*ctx.peer_namespace(), str(PEER), *map(str, args)]


    def client_joins(ctx, port):
        """The client asks the game on port to join (its answer decides what follows)."""
        _game = ctx.game('client')
        atomic_write(_game.control / "session.txt", f"{uuid.uuid4().hex} join {port}\n")


    def ui_element(ctx, instance, element_id):
        """Our UI's element of that id: {"shown", "text", "box": [x, y, width, height] in window pixels}."""
        return ctx.player_command(instance, {"cmd": "ui_element", "id": element_id})


    def clicks_ui(ctx, what, element_id):
        """The client's player moves the menu cursor onto our UI's element and clicks it."""
        element = ctx.ui_element("client", element_id)
        if not element.get("shown"):
            raise ctx.failure(f"[client] {what}: {element_id} is not shown")
        x, y, width, height = element["box"]
        ctx.move_cursor("client", (x + width / 2, y + height / 2))
        ctx.click("client")


    def empty_plugin(ctx):
        import struct
        fields = (b"HEDR" + struct.pack("<HfiI", 12, 1.71, 0, 0x800)
                  + b"CNAM" + struct.pack("<H", 11) + b"SkyrimCoop\0")
        return b"TES4" + struct.pack("<IIIHHHH", len(fields), 0, 0, 0, 0, 44, 0) + fields


    def load_order_file(ctx, *, _game=None):
        """The selected game's Plugins.txt (in its own prefix: each test game has its own load order)."""
        _game = ctx.game(_game)
        if WINDOWS:  # the user's own, shared by both games
            return known_folder(LOCAL_APP_DATA) / "Skyrim Special Edition/Plugins.txt"
        return _game.prefix / "pfx/drive_c/users/steamuser/AppData/Local/Skyrim Special Edition/Plugins.txt"


    def mods_loaded(ctx):
        """The bundled mods (MOD_PLUGINS) both games' load orders have active."""
        active = [{line[1:].strip().lower() for line in ctx.load_order_file(_game=ctx.game(name)).read_text().splitlines()
                   if line.startswith("*")} for name in ("", "client")]
        return [name for name in MOD_PLUGINS if all(name in each for each in active)]


    @contextlib.contextmanager
    def loads_mods(ctx):
        """Both games load the bundled mods (USSEP, Alternate Start) for the block: the duo boots again with them if it
        has not, and again with the mods it had after."""
        had = ctx.mods_loaded()
        booted = had != list(MOD_PLUGINS)
        if booted:
            ctx.restart_duo(MOD_PLUGINS)
        try:
            yield
        finally:
            if booted:
                ctx.restart_duo(had)


    def restart_client(ctx, plugins, dropped=True):
        """Starts the client game again with `plugins` as its Plugins.txt; it joins nothing yet. A game
        killed in a session says no goodbye: the host must notice it stopped answering (enet's timeout,
        up to 30 s) and drop the player, or the next game on that connection is taken for it."""
        _game = ctx.game('client')
        ctx.stop_game(_game=_game)
        if dropped:
            ctx.wait_for("[host] drops the client whose game ended", lambda: not ctx.game_state("").get("players"), 40, _game=_game)
            _game = ctx.game('client')
        ctx.load_order_file(_game=_game).write_bytes(plugins)
        ctx.launch(argparse.Namespace(cell="QASmoke", save=None, boot_timeout=BOOT_TIMEOUT, world_timeout=WORLD_TIMEOUT), ctx.new_run_dir("restart"), _game=_game)
        ctx.run_console("player.setav magicka 5000", _game=_game)


    def difficulty(ctx, instance):
        return ctx.game_state(instance)["difficulty"]


