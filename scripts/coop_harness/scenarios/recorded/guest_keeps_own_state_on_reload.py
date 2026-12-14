"""A guest keeps its own favorites (spells, items and their keys), timed effects and camera view over a party reload and a rejoin, and the host keeps its own (bug 17).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261123-204109-guest-keeps-own-state-on-reload.jsonl, 42 calls (scripts/check_scenarios.py)
# hand-written: host-quickloads-party uses the same F5 and F9. Check each player's settings together.
from ...actions.play_verbs import CAPS_LOCK
from ...checks import join
from ...checks.combat import ids
from ...checks.session import differences, field
from ...common import FLAMES, HEALING, IRON_SWORD, TAB_KEY, TYPED_KEYS, WINDOWS
from ...errors import cleanup
from ...evidence import check, observing, sample, until

NAME = 'guest_keeps_own_state_on_reload'
TAGS = ['join', 'load', 'records', 'save', 'session']
DOC = ("The host quicksaves and quickloads both characters. Each keeps its own favorites. The guest keeps its "
       "view, damage and Always Run setting, uses its restored key and rejoins with its blessing and equipment.")

SWORD = f"0:{IRON_SWORD:X}"
GUEST = dict(favorite_spells=[f"0:{FLAMES:X}"], spell_hotkeys=[f"0:{FLAMES:X}"],
             favorite_items=[dict(hotkey=2, item=SWORD)], effect_spells=["0:FB99A"])
HOST = dict(favorite_spells=[f"0:{HEALING:X}"], spell_hotkeys=["", f"0:{HEALING:X}"])
VIEW = dict(first_person=False, always_run=False)
HANDS = [FLAMES, 0x13790]


def player_state(ctx, game):
    with observing(f"[{game}] personal settings"):
        return ctx.player_command(game, {"cmd": "player_state"})


def guest_key(ctx, key):
    """Keep the recorded device check on Linux. Windows test games ignore physical devices by default."""
    with observing(f"guest input before pressing {key}"):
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
        with observing("guest's equipped hands"):
            reply = ctx.player_command("client", {"cmd": "actor", "actor": 0x14})
            state = field(field(reply, "actor", dict), "state", dict)
            return ids(state.get("hands"), "hands", 2)

    check(ctx, "guest hands before pressing the restored key", hands(),
          lambda held: ["Flames already equipped"] if held[0] == FLAMES else [], setup=True)
    guest_key(ctx, "1")

    def equipped():
        row = dict(hands=hands())
        problems = differences(row, dict(hands=HANDS))
        sample(ctx, "guest hands after pressing 1", row, problems)
        return not problems

    ctx.wait_for("key 1 equips Flames in the left hand and leaves the axe in the right", equipped, 5)


def guest_settings(ctx, when, expected):
    state = until(ctx, f"[guest] favorite spells after {when}", lambda: player_state(ctx, "guest"),
                  lambda row: differences(row, {"favorite_spells": GUEST["favorite_spells"]}), 5)
    check(ctx, f"[guest] own settings after {when}", state, lambda row: join.saved_settings(row, expected))


def kept_favorite(ctx):
    with observing("guest sword before the quicksave"):
        guest = ctx.player_record("client")
        key = field(guest, "key", str)
        count = field(field(guest, "items", dict), SWORD, int)
    check(ctx, "[guest] has the favorite sword", count,
          lambda n: [] if n > 0 else [f"expected at least one iron sword, saw {n}"], setup=True)

    def read():
        with observing("host's saved guest favorites"):
            record = ctx.kept_records("").get(key)
            if record is None:
                return dict(kept=False)
            items = record.get("items")
            return dict(kept=True, swords=items.get(SWORD, 0) if isinstance(items, dict) else None,
                        favorite_items=(record.get("own") or {}).get("favorite_items"))

    expected = dict(kept=True, swords=count, favorite_items=GUEST["favorite_items"])
    until(ctx, f"[host] keeps guest {key}'s sword and its hotkey together", read,
          lambda row: differences(row, expected), 10)


def run(ctx):
    try:
        ctx.name_players()
        guest_key(ctx, "f")
        guest_key(ctx, "Caps_Lock")
        until(ctx, "[guest] third person and walking before the save", lambda: player_state(ctx, "guest"),
              lambda row: differences(row, VIEW), 5, setup=True)
        ctx.console_on("client", "player.cast FB99A player left")
        ctx.console_on("client", "player.setav healrate 0")
        ctx.console_on("client", "player.damageav health 40")
        ctx.console_on("client", f"player.additem {IRON_SWORD:X} 1")
        with observing("staging the players' favorites"):
            stage_favorites(ctx, "client", [(FLAMES, 0), (IRON_SWORD, 2)])
            stage_favorites(ctx, "", [(HEALING, 1)])

        # The save restores the heal rate, so allow some recovery after loading.
        expected = dict(GUEST, **VIEW, damage=[-40.0, 0.0, 0.0])
        check(ctx, "[guest] personal state before F5", player_state(ctx, "guest"),
              lambda row: join.saved_settings(row, expected), setup=True)
        check(ctx, "[host] Healing bound to 2 before F5", player_state(ctx, "host"),
              lambda row: differences(row, HOST), setup=True)
        kept_favorite(ctx)

        ctx.host_loads_party(quick=True)
        guest_settings(ctx, "quickload", expected)
        check(ctx, "[host] keeps Healing bound to 2 after quickload", player_state(ctx, "host"),
              lambda row: differences(row, HOST))
        use_restored_key(ctx)
        ctx.expect("guest_player", "actor", game="guest", value=HANDS, field="state.hands", seconds=5)

        ctx.disconnect_client()
        ctx.joins_with_world(what="with its own favorites and effects")
        guest_settings(ctx, "rejoin", GUEST)
        # The hands must hold Flames and the axe, even though the console cast selected a blessing.
        ctx.expect("guest_player", "actor", game="guest", value=HANDS, field="state.hands", seconds=5)
    finally:
        with cleanup(ctx):
            state = player_state(ctx, "guest")
            for setting, key in (("first_person", "f"), ("always_run", "Caps_Lock")):
                with cleanup(ctx), observing(f"restore guest {setting}"):
                    if not field(state, setting, bool):
                        guest_key(ctx, key)
        with cleanup(ctx):
            ctx.unstage()
