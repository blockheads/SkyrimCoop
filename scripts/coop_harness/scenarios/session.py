"""Party HUD updates, refused admissions and the native stack boundary."""
from contextlib import ExitStack, contextmanager

from ..checks import Missing, session
from ..checks.session import differences, field
from ..common import GAME, MAIN_LIST, MAIN_MENU_STATE, TEST_PLUGIN
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..objects import StandInHost
from ..checks.inventory import lines_since


def scenario_party_panel(ctx):
    """Check both names across a hot reload and both level changes on the existing copies."""
    panel_across_reload(ctx)
    panel_levels(ctx)


def panel_across_reload(ctx):
    with _party_activity(ctx, "", "client"):
        ctx.party_panel_lists_the_other("now")
    ctx.reload_games()
    ctx.party_panel_lists_the_other("after a hot reload")


def panel_levels(ctx):
    levels = {who: ctx.game_state(who).get("level") for who in ("", "client")}
    for owner, viewer in (("client", ""), ("", "client")):
        _advance_level(ctx, owner, viewer, levels[owner])


def _advance_level(ctx, owner, viewer, level):
    copy = ctx.player_copy(viewer)
    if not copy or type(level) is not int:
        raise Inconclusive(f"[{viewer or 'host'}] missing copy {copy} or starting level {level}")
    # Damage wakes the first label. Restoring health wakes the second.
    with _party_activity(ctx, owner):
        ctx.party_panel_shows_level(viewer, level, "now")
        ctx.console_on(owner, "player.advlevel")
        until(ctx, f"[{owner or 'host'}] the player is level {level + 1}",
              lambda: ctx.game_state(owner).get("level"), lambda now: differences({"level": now}, {"level": level + 1}), 5)
    ctx.party_panel_shows_level(viewer, level + 1, f"after the {owner or 'host'}'s level-up")

    def existing_copy():
        current = ctx.player_copy(viewer)
        if current != copy:
            check(ctx, "the level change replaced the player's copy", {"copy": current},
                  lambda row: differences(row, {"copy": copy}))
        identity = ctx.actor_state(viewer, copy).get("identity") or {}
        return dict(copy=current, level=identity.get("level"))

    until(ctx, f"[{viewer or 'host'}] the existing copy's base has its owner's level",
          existing_copy, lambda row: differences(row, {"level": level + 1}), 5)


@contextmanager
def _party_activity(ctx, *players):
    """A settled party's HUD fades after eight seconds. A level-up alone does not wake it."""
    def restore(player, amount):
        with cleanup(ctx):
            ctx.console_on(player, f"player.restoreav health {amount}")

    with ExitStack() as repairs:
        for player in players:
            observer = "" if player else "client"
            try:
                before = session.roster_health(ctx.game_state(observer).get("players"))
                health = field({"health": ctx.player_health(player)}, "health", int, float)
            except Missing as error:
                raise Inconclusive(f"[{player or 'host'}] cannot stage party activity: {error}") from error
            amount = int(health / 5)
            if amount < 1 or before <= 0:
                raise Inconclusive(f"[{player or 'host'}] insufficient health to stage party activity")
            ctx.console_on(player, f"player.damageav health {amount}")
            repairs.callback(restore, player, amount)
            until(ctx, f"[{observer or 'host'}] the other player's health drops in the roster",
                  lambda: dict(before=before, players=ctx.game_state(observer).get("players")),
                  session.damage_problems, 5, setup=True)
        yield


def _refused(ctx, request, port, seconds, plugin=None):
    if not isinstance(request, str) or not request:
        raise Inconclusive("No request id for the refused join")

    def read():
        status = ctx.guest.read_status(live=True)
        if not status:
            return None
        attempt = field(status, "session", dict)
        row = dict(request=attempt.get("request"), port=attempt.get("port"), join=field(status, "game", dict).get("join"),
                   attempt=dict(request=request, port=port))
        if row["request"] == request and (row["join"] or {}).get("state") == "joined":
            check(ctx, "[guest] a refused join was admitted", row, lambda r: ["joined the party"])
        return row

    reason = f"extra {plugin}" if plugin else "a full party"
    return until(ctx, f"[guest] refused for {reason}", read,
                 lambda row: session.refusal_problems(row, plugin), seconds)["join"]


def scenario_join_panel_shows_refusal(ctx):
    """Copy and dismiss the full-party refusal without clicking through to the main menu."""
    load_order = ctx.load_order_file(_game=ctx.game("client")).read_bytes()
    ctx.restart_client_at_main_menu()
    try:
        until(ctx, "[guest] the main menu lists its entries",
              lambda: ctx.menu_var("client", "Main Menu", f"{MAIN_LIST}.selectedEntry.index"),
              lambda index: [] if type(index) in (int, float) and index >= 0 else [f"selection {index}"], 30, setup=True)
        before = ctx.menu_var("client", "Main Menu", MAIN_MENU_STATE)
        if not isinstance(before, str) or not before:
            raise Inconclusive("Unreadable initial main menu state")
        with StandInHost(ctx, "full") as port:
            receipt = ctx.player_command("client", {"cmd": "join_world", "port": port})
            refusal = _refused(ctx, receipt.get("request"), port, 15)
        _copy_and_dismiss(ctx, refusal["message"])
        check(ctx, "[guest] the main menu ignored the clicks",
              {"state": ctx.menu_var("client", "Main Menu", MAIN_MENU_STATE)}, lambda row: differences(row, {"state": before}))
    finally:
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
            ctx.rejoin_client()


def _copy_and_dismiss(ctx, message):
    def clipboard():
        reply = ctx.guest.rpc({"cmd": "clipboard"}) or {}
        if reply.get("ok") is True and isinstance(reply.get("text"), str):
            return reply["text"].splitlines()

    until(ctx, f"[guest] join panel shows {message!r}", lambda: ctx.ui_element("client", "join-message"),
          lambda row: session.notice_problems(row, message), 10)
    ctx.clicks_ui("copies the details", "copy")
    until(ctx, "[guest] Copy puts the reason and the sentence on the clipboard",
          clipboard, lambda lines: session.clipboard_problems(lines, message), 5)
    ctx.clicks_ui("goes back", "back")
    until(ctx, "[guest] Back puts the panel away", lambda: ctx.ui_element("client", "join-panel"),
          lambda row: differences(row, {"shown": False}), 5)


def scenario_join_refused_plugins_differ(ctx):
    """Join with one extra plugin, verify both accounts of the refusal, then restore and rejoin."""
    original = ctx.load_order_file(_game=ctx.game("client")).read_bytes()
    plugin = GAME / "Data" / TEST_PLUGIN
    fixture = ctx.empty_plugin()
    try:
        stream = plugin.open("xb")
    except FileExistsError as error:
        # A killed run can leave our generated empty plugin behind. Never overwrite a user's mod.
        if plugin.is_symlink() or not plugin.is_file() or plugin.read_bytes() != fixture:
            raise Inconclusive(f"Already present before the plugin mismatch test: {plugin}") from error
        stream = None
    try:
        if stream is not None:
            with stream:
                stream.write(fixture)
        ctx.restart_client(original.rstrip(b"\n") + f"\n*{TEST_PLUGIN}\n".encode())
        port = ctx.session_port()
        before = ctx.system_chat("")
        _refused(ctx, ctx.client_joins(port), port, 30, TEST_PLUGIN)
        suffix = "couldn't join: their plugins differ from yours (1 difference)."
        until(ctx, "[host] chat reports the plugin difference", lambda: lines_since(before, ctx.system_chat("")),
              lambda lines: [] if any(line.endswith(suffix) for line in lines) else [f"missing new line ending {suffix!r}"], 10)
        check(ctx, "[host] no guests after refusal", {"players": ctx.game_state("").get("players")},
              lambda row: differences(row, {"players": []}))
    finally:
        if stream is not None:
            with cleanup(ctx):
                plugin.unlink(missing_ok=True)
        with cleanup(ctx):
            ctx.restart_client(original, dropped=False)
    ctx.rejoin_client()
    until(ctx, "[guest] joined", lambda: ctx.join_status("client"), lambda row: differences(row, {"state": "joined"}), 5)


def scenario_stack_walk_stops_at_stub(ctx):
    """The walk ends at the stub on both games, without guessing another frame."""
    rows = {who: ctx.player_command(who, {"cmd": "stack_walk_check"}) for who in ("", "client")}
    check(ctx, "stack walk stops at the stub in both games", rows,
          lambda pair: [f"[{who or 'host'}] {p}" for who, row in pair.items() for p in session.stub_problems(row)])
