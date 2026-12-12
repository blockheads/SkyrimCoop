"""A guest keeps its own favorites (spells, items and their keys), timed effects and camera view over a party reload and a rejoin, and the host keeps its own (bug 17).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261123-204109-guest-keeps-own-state-on-reload.jsonl, 42 calls (scripts/check_scenarios.py)
# Trimmed by hand: the session's searches for a long timed effect and its bare readouts; the spell key check, the
# post-review checks (damage, Always Run, the key pressed, the record's stack, the hands after the rejoin) and the cleanup added.
from ...common import FLAMES, HEALING, IRON_SWORD, TAB_KEY, TYPED_KEYS, WINDOWS
from ...actions.play_verbs import CAPS_LOCK

NAME = 'guest_keeps_own_state_on_reload'
TAGS = ['join', 'load', 'records']
DOC = 'A guest keeps its own favorites (spells, items and their keys), timed effects and camera view over a party reload and a rejoin, and the host keeps its own (bug 17).'


def guest_key(ctx, key):
    """Keep the recorded device check on Linux. Windows test games ignore physical devices by default."""
    ctx.wait_for("the guest takes keyboard input", lambda: ctx.takes_input("client"), 10)
    if WINDOWS:
        ctx.tap_key("client", CAPS_LOCK if key == "Caps_Lock" else TYPED_KEYS[key][0])
    else:
        ctx.hold_key("client", key, 0.1)


def stage_favorites(ctx, game, bindings):
    """Stage before opening any inventory reader. Closing Favorites signals the real progress capture."""
    ctx.wait_for("the player takes input before staging favorites", lambda: ctx.takes_input(game), 10)
    for form, slot in bindings:
        ctx.player_command(game, {"cmd": "favorite", "form": form, "hotkey": slot})
    ctx.tap_key(game, TYPED_KEYS["q"][0])
    ctx.wait_for("the player opens Favorites", lambda: "FavoritesMenu" in ctx.menus(game), 5)
    ctx.tap_key(game, TAB_KEY)
    ctx.wait_for("the player closes Favorites", lambda: ctx.takes_input(game), 5)


def use_restored_key(ctx):
    def hands():
        return ctx.player_command("client", {"cmd": "actor", "actor": 0x14})["actor"]["state"]["hands"]
    if hands()[0] == FLAMES:
        raise ctx.failure("Flames already equipped before pressing the restored key")
    guest_key(ctx, "1")
    ctx.wait_for("key 1 equips Flames in the left hand and leaves the axe in the right",
                 lambda: hands() == [FLAMES, 0x13790], 5)


def run(ctx):
    try:
        ctx.name_players()
        guest_key(ctx, 'f')
        guest_key(ctx, 'Caps_Lock')
        ctx.expect_player('first_person', 'guest', False, seconds=5)
        ctx.expect_player('always_run', 'guest', False, seconds=5)
        ctx.console_on('client', 'player.cast FB99A player left')
        ctx.console_on('client', 'player.setav healrate 0')
        ctx.console_on('client', 'player.damageav health 40')
        ctx.console_on('client', 'player.additem 12EB7 1')
        stage_favorites(ctx, 'client', [(FLAMES, 0), (IRON_SWORD, 2)])
        stage_favorites(ctx, '', [(HEALING, 1)])
        ctx.expect_player('spell_hotkeys', 'guest', ['0:12FCD'])
        ctx.expect_player('favorite_items', 'guest', [{'hotkey': 2, 'item': '0:12EB7'}])
        ctx.expect_player('spell_hotkeys', 'host', ['', '0:12FCC'])
        # Hand-written (2026-12-04): the record holds the stack too: the last run's leave record keeps its favorite without it.
        held = ctx.player_record('client')['items'].get('0:12EB7')
        if not held:
            raise ctx.failure("the guest has no iron sword to keep")
        ctx.expect('guest record item', 'kept', within=5.0, value=held, field='items.0:12EB7', seconds=10.0)
        ctx.expect('guest record', 'kept', within=5.0, value=[{'hotkey': 2, 'item': '0:12EB7'}], field='own.favorite_items', seconds=10.0)
        ctx.host_loads_party(quick=True)
        ctx.expect('guest favorites', 'player', within=5.0, game='guest', value=['0:12FCD'], field='favorite_spells', seconds=5.0)
        ctx.expect('guest spell key', 'player', within=5.0, game='guest', value=['0:12FCD'], field='spell_hotkeys', seconds=0.0)
        ctx.expect('guest item favorites', 'player', within=5.0, game='guest', value=[{'hotkey': 2, 'item': '0:12EB7'}], field='favorite_items', seconds=0.0)
        ctx.expect('guest blessing', 'player', within=5.0, game='guest', value=['0:FB99A'], field='effect_spells', seconds=0.0)
        ctx.expect('guest third person', 'player', within=5.0, game='guest', value=False, field='first_person', seconds=0.0)
        ctx.expect('host favorites', 'player', within=5.0, game='host', value=['0:12FCC'], field='favorite_spells', seconds=0.0)
        # Hand-written after review: its damage (regenerating again: the heal rate is the save's), Always Run, and the
        # restored key as the player uses it.
        ctx.expect('guest damage', 'player', within=20.0, game='guest', value=[-40.0, 0.0, 0.0], field='damage', seconds=0.0)
        ctx.expect('guest always run', 'player', game='guest', value=False, field='always_run', seconds=0.0)
        ctx.expect_player('spell_hotkeys', 'host', ['', '0:12FCC'])
        use_restored_key(ctx)
        ctx.expect('guest_player', 'actor', game='guest', value=[0x12FCD, 0x13790], field='state.hands', seconds=5.0)
        ctx.disconnect_client()
        ctx.joins_with_world(what='with its own favorites and effects')
        ctx.expect('guest favorites after rejoin', 'player', within=5.0, game='guest', value=['0:12FCD'], field='favorite_spells', seconds=5.0)
        ctx.expect_player('spell_hotkeys', 'guest', ['0:12FCD'])
        ctx.expect('guest item favorites after rejoin', 'player', within=5.0, game='guest', value=[{'hotkey': 2, 'item': '0:12EB7'}], field='favorite_items', seconds=0.0)
        ctx.expect('guest blessing after rejoin', 'player', within=5.0, game='guest', value=['0:FB99A'], field='effect_spells', seconds=0.0)
        # Hand-written (2026-12-04): its hands hold what they held, not the blessing its cast only selected.
        ctx.expect('guest_player', 'actor', game='guest', value=[0x12FCD, 0x13790], field='state.hands', seconds=5.0)
    finally:
        # The guest's view and Always Run back to the baseline's (first person, running).
        state = ctx.player_command('client', {'cmd': 'player_state'})
        if not state.get('first_person', True):
            guest_key(ctx, 'f')
        if not state.get('always_run', True):
            guest_key(ctx, 'Caps_Lock')
        ctx.unstage()
