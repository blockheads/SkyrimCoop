"""Actions for the co-op harness."""
import argparse
import contextlib
import os
import uuid
from ..checks import join, session, visits
from ..checks.session import differences
from ..evidence import check, sample, until
from ..common import BOOT_TIMEOUT, CLIENT_NETNS, KILLED_GAME_DROP, MOD_PLUGINS, PEER, PEER_BUILD, WINDOWS, WORLD_TIMEOUT
from ..game import LOCAL_APP_DATA, between_visits, known_folder, main_menu_ready, playing_as
from ..utilities import atomic_write


def _party_row(ctx, instance):
    return dict(players=ctx.game_state(instance).get("players"), members=ctx.session_ui(instance).get("members"))


def party_visit(ctx, previous=None):
    """Only a new shared world with the original guest seat can prove a host load."""
    def read():
        row = dict(host=visits.status_view(ctx.host.rpc({"cmd": "status"})),
                   guest=visits.status_view(ctx.guest.rpc({"cmd": "status"})), previous=previous)
        lost = join.lost_session(row)
        if lost:
            sample(ctx, "host load", row, lost)
            raise ctx.failure(" | ".join(lost))
        guest, host = row["guest"], row["host"]
        if previous and guest and host and playing_as(guest, guest=True) and playing_as(host, guest=False):
            world = guest["session"].get("world")
            if (world and world != previous[0] and world == host["session"].get("world")
                    and guest["session"].get("transfer") is True and previous[1] is not None
                    and previous[1] != guest["player_id"]):
                check(ctx, "host load", row, join.world_problems)
        return row

    pair = until(ctx, "both players installed in the host's world", read, join.world_problems, 195)
    return pair["host"]["session"]["world"], pair["guest"]["player_id"]


def host_alone(ctx, label, timeout, *, hosting=True):
    def roster():
        game = ctx.game_state("")
        return dict(hosting=game.get("hosting"), players=game.get("players"))

    expected = dict(players=[])
    if hosting:
        expected["hosting"] = True
    until(ctx, label, roster, lambda row: differences(row, expected), timeout)


def _returned_guest(ctx, label):
    return until(ctx, label, lambda: visits.status_view(ctx.guest.read_status(live=True)),
                 lambda row: [] if between_visits(row) else ["waiting for solo play or the main menu"], 120)


class SessionActions:
    def rejoin_client(ctx):
        """The client joins the host's running session again, leaving it first if it is still in it."""
        if ctx.game_state("client").get("online"):
            ctx.disconnect_client()
        status = _returned_guest(ctx, "[guest] ready to rejoin")
        if main_menu_ready(status):
            ctx.joins_with_world("rejoins from the main menu")
            return
        ctx.start_session(f"join {ctx.session_port()}", _game=ctx.guest)
        ctx.wait_for("Each game shows the other player again", ctx.both_see_each_other, 30, _game=ctx.guest)


    def guest_leaves_to_main_menu(ctx):
        """Leave first. A visit from a loaded game restores it, so use System > Quit from there."""
        ctx.player_command("client", {"cmd": "leave_session"})
        status = _returned_guest(ctx, "[guest] finishes leaving")
        if not main_menu_ready(status):
            ctx.wait_for("[guest] solo game takes input", lambda: ctx.takes_input("client"), 30)
            ctx.quit_to_main_menu("client")
            until(ctx, "[guest] ready at the main menu", lambda: visits.status_view(ctx.guest.read_status(live=True)),
                  lambda row: [] if main_menu_ready(row) else ["main menu not ready"], 30)
        host_alone(ctx, "[host] keeps hosting without the departed guest", 15)


    def quit_to_main_menu(ctx, instance):
        """That game quits through its native menu (System > Quit > Main Menu)."""
        from .quit import quit_to_menu
        quit_to_menu(ctx, "" if instance in ("", "host") else "client")


    def party_panel_lists_the_other(ctx, when):
        """Each game's party panel shows the other player, with its character's health: the client's
        lists the host (as the host), the host's lists the client."""
        for instance, host in (("client", True), ("", False)):
            until(ctx, f"[{instance or 'host'}] the party panel lists the {'host' if host else 'guest'} {when}",
                  lambda: _party_row(ctx, instance), lambda row: session.panel_problems(row, host), 10)


    def party_panel_shows_level(ctx, instance, level, when):
        """Read the actual level label on the other player's row."""
        until(ctx, f"[{instance or 'host'}] the party panel shows the other player at level {level} {when}",
              lambda: _party_row(ctx, instance),
              lambda row: session.panel_problems(row, instance in ("guest", "client"), level), 5)


    def join_status(ctx, instance):
        """The game's last attempt to join: {"state", "reason", "message", "details"}."""
        return ctx.game_state(instance).get("join") or {}


    def system_chat(ctx, instance):
        """System lines currently rendered in the party chat, in display order."""
        return ctx.session_ui(instance)["system"]


    def peer_namespace(ctx):
        """The prefix that runs a command where the host's game runs: the duo's user puts both games in CLIENT_NETNS,
        whose loopback is its own. setpriv execs as this user (sudo -u would fork and keep a SIGTERM from the peer)."""
        if WINDOWS or not ctx.instance_user(_game=ctx.host):
            return []
        ctx.ensure_client_netns()
        return ["sudo", "-n", "ip", "netns", "exec", CLIENT_NETNS,
                "setpriv", f"--reuid={os.getuid()}", f"--regid={os.getgid()}", "--init-groups", "--"]


    def run_peer(ctx, *args):
        if not PEER.exists():
            raise ctx.failure(f"{PEER} missing: {PEER_BUILD}")
        return [*ctx.peer_namespace(), str(PEER), *map(str, args)]


    def client_joins(ctx, port):
        """The client asks the game on port to join (its answer decides what follows)."""
        _game = ctx.game('client')
        request = f"{uuid.uuid4().hex} join {port}"
        atomic_write(_game.control / "session.txt", request + "\n")
        _game.controls.file("session.txt")
        return request


    def ui_element(ctx, instance, element_id):
        """Our UI's element of that id: {"shown", "text", "box": [x, y, width, height] in window pixels}."""
        return ctx.player_command(instance, {"cmd": "ui_element", "id": element_id})


    def clicks_ui(ctx, what, element_id):
        """The client's player moves the menu cursor onto our UI's element and clicks it."""
        element = ctx.ui_element("client", element_id)
        check(ctx, f"[guest] {what} using {element_id}", element, session.button_problems)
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
        killed in a session says no goodbye: the host must notice it stopped answering (the link's silence limit,
        lost within 60 s) and drop the player, or the next game on that connection is taken for it."""
        _game = ctx.game('client')
        ctx.stop_game(_game=_game)
        if dropped:
            host_alone(ctx, "[host] drops the guest whose game ended", KILLED_GAME_DROP, hosting=False)
            _game = ctx.game('client')
        ctx.load_order_file(_game=_game).write_bytes(plugins)
        ctx.launch(argparse.Namespace(cell="QASmoke", save=None, boot_timeout=BOOT_TIMEOUT, world_timeout=WORLD_TIMEOUT), ctx.new_run_dir("restart"), _game=_game)
        ctx.run_console("player.setav magicka 5000", _game=_game)


    def difficulty(ctx, instance):
        """Current native difficulty used by damage calculations."""
        return ctx.player_command(instance, {"cmd": "difficulty"})["difficulty"]


