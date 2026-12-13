"""Scenarios session for the co-op harness."""
from contextlib import ExitStack, contextmanager

from ..common import (
    GAME,
    MAIN_LIST,
    MAIN_MENU_STATE,
    TEST_PLUGIN,
)
from ..objects import StandInHost


@contextmanager
def _party_activity(ctx, *players):
    """A settled party's HUD fades after eight seconds. A level-up alone does not wake it."""
    def roster_health(observer):
        rows = ctx.game_state(observer).get("players", [])
        return rows[0]["health"] if len(rows) == 1 else -1

    with ExitStack() as cleanup:
        for player in players:
            observer = "" if player else "client"
            before = roster_health(observer)
            amount = int((ctx.player_health(player) or 0) / 5)
            if amount < 1 or before <= 0:
                raise ctx.failure(f"[{player or 'host'}] insufficient health to stage party activity")
            ctx.console_on(player, f"player.damageav health {amount}")
            cleanup.callback(ctx.console_on, player, f"player.restoreav health {amount}")
            ctx.wait_for(f"[{observer or 'host'}] the other player's health drops in the roster",
                         lambda: 0 < roster_health(observer) < before, 5)
        yield


def scenario_party_panel(ctx):
    """The party panel (the in-game UI) lists the other player in each game, with its health, and
    still does after both games hot reload."""
    with _party_activity(ctx, "", "client"):
        ctx.party_panel_lists_the_other("now")
    ctx.reload_games()
    ctx.party_panel_lists_the_other("after a hot reload")


def scenario_party_shows_levels(ctx):
    """Each party panel shows the other player's level, and a level-up in either game (the console's
    advlevel, as a level-up raises it) reaches the other's panel. The baseline puts the levels back."""
    levels = {instance: ctx.game_state(instance)["level"] for instance in ("", "client")}
    for instance, other in (("client", ""), ("", "client")):
        level = levels[instance]
        copy = ctx.player_copy(other)
        if copy is None:
            raise ctx.failure(f"[{other or 'host'}] no copy to check its base level")
        # Damage wakes the first label. Restoring health wakes the second.
        with _party_activity(ctx, instance):
            ctx.party_panel_shows_level(other, level, "now")
            ctx.console_on(instance, "player.advlevel")
            ctx.wait_for(f"[{instance or 'host'}] the player is level {level + 1}",
                         lambda: ctx.game_state(instance)["level"] == level + 1, 5)
        ctx.party_panel_shows_level(other, level + 1, f"after the {instance or 'host'}'s level-up")

        def updated():
            if ctx.player_copy(other) != copy:
                raise ctx.failure("the level change replaced the player's copy")
            return ctx.actor_state(other, copy).get("identity", {}).get("level") == level + 1

        ctx.wait_for(f"[{other or 'host'}] the existing copy's base has its owner's level", updated, 5)


def scenario_join_panel_shows_refusal(ctx):
    """A friend's game at the main menu is refused (a full session): the join panel shows why, Copy puts the
    reason and the sentence on the clipboard, and Back puts the panel away while the main menu takes none of the
    clicks (UiService, UiInput). The client's game then starts again as the duo's."""
    _game = ctx.game('client')
    load_order = ctx.load_order_file(_game=_game).read_bytes()
    ctx.restart_client_at_main_menu()
    try:
        ctx.wait_for("[client] the main menu lists its entries",
                 lambda: ctx.menu_var("client", "Main Menu", f"{MAIN_LIST}.selectedEntry.index") is not None, 30, _game=_game)
        menu_state = ctx.menu_var("client", "Main Menu", MAIN_MENU_STATE)
        with StandInHost(ctx, "full") as port:
            ctx.player_command("client", {"cmd": "join_world", "port": port})
            ctx.wait_for("[client] host refused the join because the party is full",
                         lambda: (status := ctx.join_status("client")).get("reason") == "refused"
                         and "full" in status.get("message", ""), 15, _game=_game)
        message = ctx.join_status("client")["message"]
        ctx.wait_for(f"[client] the join panel says why: {message!r}",
                 lambda: (shown := ctx.ui_element("client", "join-message")).get("shown") and shown.get("text") == message, 10, _game=_game)
        ctx.clicks_ui("copies the details", "copy")
        ctx.wait_for("[client] Copy puts the reason and the sentence on the clipboard",
                 lambda: {"reason refused", f"message {message}"} <= set(ctx.player_command("client", {"cmd": "clipboard"})["text"].splitlines()), 5, _game=_game)
        ctx.clicks_ui("goes back", "back")
        ctx.wait_for("[client] Back puts the panel away", lambda: not ctx.ui_element("client", "join-panel").get("shown"), 5, _game=_game)
        if (now := ctx.menu_var("client", "Main Menu", MAIN_MENU_STATE)) != menu_state:
            raise ctx.failure(f"[client] the main menu took the clicks: its state is {now!r}, was {menu_state!r}")
    finally:  # the duo's character again, in QASmoke, joined
        ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
        ctx.rejoin_client()

def scenario_join_refused_plugins_differ(ctx):
    """Two real games with different load orders: the client game restarts with one plugin more
    than the host, asks the host to join and is refused with that difference listed; the host's chat
    says why. The client then restarts with the host's load order and joins again."""
    _game = ctx.game('client')
    original = ctx.load_order_file(_game=_game).read_bytes()
    (GAME / "Data" / TEST_PLUGIN).write_bytes(ctx.empty_plugin())  # inactive unless a load order lists it
    try:
        ctx.restart_client(original.rstrip(b"\n") + f"\n*{TEST_PLUGIN}\n".encode())
        _game = ctx.game('')
        port = (_game.read_status() or {}).get("session", {}).get("port")
        ctx.client_joins(port)
        ctx.wait_for(f"[client] refused: mods_differ, extra {TEST_PLUGIN}",
                 lambda: (status := ctx.join_status("client"))["state"] == "refused" and status["reason"] == "mods_differ"
                 and status["details"] == [f"extra {TEST_PLUGIN}"], 30, _game=_game)
        ctx.wait_for("[host] the chat says the client's plugins differ",
                 lambda: any(line.endswith("couldn't join: their plugins differ from yours (1 difference).")
                             for line in ctx.system_chat("")), 10, _game=_game)
        if ctx.game_state("").get("players"):
            raise ctx.failure(f"[host] lists players after a refusal: {ctx.game_state('').get('players')}")
    finally:
        # Put the client back whatever failed: its own load order, the plugin gone.
        (GAME / "Data" / TEST_PLUGIN).unlink(missing_ok=True)
        ctx.restart_client(original, dropped=False)
    ctx.rejoin_client()
    ctx.wait_for("[client] joined", lambda: ctx.join_status("client")["state"] == "joined", 5, _game=_game)


def scenario_stack_walk_stops_at_stub(ctx):
    """Our stack walk, under a stub with a frame of its own and no unwind data (the shape of SKSE's camera hook),
    ends at the stub on both games: no frame guessed past it, no crash."""
    for name in ("", "client"):
        walk = ctx.player_command(name, {"cmd": "stack_walk_check"})
        if not walk["ends_at_stub"]:
            raise ctx.failure(f"[{name or 'host'}] the walk went past the stub (returns at {walk['stub_return']}): {walk['frames']}")
