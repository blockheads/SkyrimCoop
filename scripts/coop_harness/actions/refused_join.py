"""A guest at the main menu asks to join and is refused, then joins once its mods match the host's."""
import html
from contextlib import contextmanager

from .session import host_alone
from ..checks import session as rules
from ..checks.inventory import lines_since, message
from ..checks.session import differences, field
from ..common import GAME, MAIN_LIST, MAIN_MENU_STATE, TEST_PLUGIN
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..objects import StandInHost


@contextmanager
def guest_with_extra_mod(ctx):
    """The guest waits at the main menu with one plugin that the host lacks.

    Afterwards its game starts again with the host's load order."""
    original = ctx.load_order_file(_game=ctx.guest).read_bytes()
    plugin, planted = _plant_plugin(ctx)
    try:
        ctx.stop_game(_game=ctx.guest)
        ctx.load_order_file(_game=ctx.guest).write_bytes(original.rstrip(b"\n") + f"\n*{TEST_PLUGIN}\n".encode())
        ctx.restart_client_at_main_menu()
        yield RefusedGuest(ctx)
    finally:
        if planted:
            with cleanup(ctx):
                plugin.unlink(missing_ok=True)
        with cleanup(ctx):
            ctx.restart_client(original, dropped=bool(ctx.game_state("client").get("online")))


def guest_joins(ctx):
    ctx.rejoin_client()
    until(ctx, "[guest] joined", lambda: ctx.join_status("client"), lambda row: differences(row, {"state": "joined"}), 5)


def _plant_plugin(ctx):
    """An empty plugin in the game's Data, and whether this run wrote it."""
    plugin = GAME / "Data" / TEST_PLUGIN
    empty = ctx.empty_plugin()
    try:
        with plugin.open("xb") as stream:
            stream.write(empty)
    except FileExistsError as error:
        # A killed run can leave our generated empty plugin behind. Never overwrite a user's mod.
        if plugin.is_symlink() or not plugin.is_file() or plugin.read_bytes() != empty:
            raise Inconclusive(f"Already present before the plugin mismatch test: {plugin}") from error
        return plugin, False
    return plugin, True


class RefusedGuest:
    def __init__(self, ctx):
        self.ctx = ctx
        until(ctx, "[guest] the main menu lists its entries",
              lambda: ctx.menu_var("client", "Main Menu", f"{MAIN_LIST}.selectedEntry.index"),
              lambda index: [] if type(index) in (int, float) and index >= 0 else [f"selection {index}"], 30, setup=True)
        self.menu = check(ctx, "[guest] the main menu before joining", self._menu_state(),
                          lambda row: [] if field(row, "state", str) else ["no main menu state"], setup=True)

    def asks_host(self):
        self.chat = self.ctx.system_chat("")
        self._asks(self.ctx.session_port())

    def asks_full_party(self):
        """A stand-in host answers as a full party does. Filling a real one takes a lobby of players."""
        with StandInHost(self.ctx, "full") as port:
            self._asks(port)

    def _asks(self, port):
        """One request from the main menu, followed until the host has answered it."""
        ctx = self.ctx
        request = ctx.player_command("client", {"cmd": "join_world", "port": port}).get("request")
        if not isinstance(request, str) or not request:
            raise Inconclusive("No request id for the refused join")

        def answer():
            status = ctx.guest.read_status(live=True)
            if not status:
                return None
            attempt = field(status, "session", dict)
            return dict(request=attempt.get("request"), port=attempt.get("port"),
                        join=field(status, "game", dict).get("join"), attempt=dict(request=request, port=port))

        reply = until(ctx, "[guest] the host answers this join", answer, rules.join_answered, 30)
        self.refusal = check(ctx, "[guest] the host refuses the join", reply["join"],
                             lambda row: differences(row, dict(state="refused")))

    def expect_extra_mod_named(self):
        check(self.ctx, f"[guest] refused for {TEST_PLUGIN}", self.refusal, lambda row: rules.extra_mod(row, TEST_PLUGIN))

    def expect_party_full(self):
        check(self.ctx, "[guest] refused for a full party", self.refusal, rules.full_party)

    def expect_host_told(self):
        """The host's chat gives the same reason in one line."""
        ctx, reason = self.ctx, f"A guest couldn't join. {self.refusal['message']}"
        until(ctx, "[host] the chat says why the guest could not join", lambda: lines_since(self.chat, ctx.system_chat("")),
              lambda lines: message(lines, reason), 10)

    def expect_host_undisturbed(self):
        host_alone(self.ctx, "[host] keeps hosting without the refused guest", 5)

    def expect_reason_shown(self):
        until(self.ctx, f"[guest] the join panel shows {self.refusal['message']!r}", self._panel_text,
              lambda row: rules.notice_problems(row, self.refusal["message"]), 10)

    def copies_reason(self):
        self.ctx.clicks_ui("copies the details", "copy")

    def expect_reason_copied(self):
        until(self.ctx, "[guest] Copy puts the whole refusal on the clipboard", self._clipboard,
              lambda lines: rules.clipboard_problems(lines, self.refusal), 5)

    def goes_back(self):
        self.ctx.clicks_ui("goes back", "back")

    def expect_at_main_menu(self):
        """The panel is gone and neither click reached the menu behind it."""
        until(self.ctx, "[guest] Back puts the panel away", lambda: self.ctx.ui_element("client", "join-panel"),
              lambda row: differences(row, {"shown": False}), 5)
        check(self.ctx, "[guest] the main menu ignored the clicks", self._menu_state(),
              lambda row: differences(row, self.menu))

    def _menu_state(self):
        return dict(state=self.ctx.menu_var("client", "Main Menu", MAIN_MENU_STATE))

    def _panel_text(self):
        row = self.ctx.ui_element("client", "join-message")
        return dict(row, text=html.unescape(row["text"])) if isinstance(row.get("text"), str) else row

    def _clipboard(self):
        reply = self.ctx.guest.rpc({"cmd": "clipboard"}) or {}
        if reply.get("ok") is True and isinstance(reply.get("text"), str):
            return reply["text"].splitlines()
