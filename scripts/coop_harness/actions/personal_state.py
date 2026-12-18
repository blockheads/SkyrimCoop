"""What each player keeps for itself over a quickload and a rejoin: favorites, keys, effects, damage and view."""
from contextlib import contextmanager

from .play_verbs import CAPS_LOCK
from ..checks import join
from ..checks.combat import ids
from ..checks.session import differences, field
from ..common import FLAMES, HEALING, IRON_SWORD, TAB_KEY, TYPED_KEYS, WINDOWS
from ..errors import cleanup
from ..evidence import check, observing, until

SWORD = f"0:{IRON_SWORD:X}"
IRON_WAR_AXE = 0x13790
BLESSING = 0xFB99A
GUEST = dict(favorite_spells=[f"0:{FLAMES:X}"], spell_hotkeys=[f"0:{FLAMES:X}"],
             favorite_items=[dict(hotkey=2, item=SWORD)], effect_spells=[f"0:{BLESSING:X}"])
HOST = dict(favorite_spells=[f"0:{HEALING:X}"], spell_hotkeys=["", f"0:{HEALING:X}"])
VIEW = dict(first_person=False, always_run=False)
# The save restores the heal rate, so allow some recovery after loading.
HURT = dict(damage=[-40.0, 0.0, 0.0])
HANDS = [FLAMES, IRON_WAR_AXE]


@contextmanager
def personal_states(ctx):
    """The guest is back in first person and running at the end."""
    try:
        yield PersonalStates(ctx)
    finally:
        with cleanup(ctx):
            state = player_state(ctx, "guest")
            for setting, key in (("first_person", "f"), ("always_run", "Caps_Lock")):
                with cleanup(ctx), observing(f"restore guest {setting}"):
                    if not field(state, setting, bool):
                        guest_key(ctx, key)


class PersonalStates:
    def __init__(self, ctx):
        self.ctx = ctx

    def guest_walks_in_third_person(self):
        guest_key(self.ctx, "f")
        guest_key(self.ctx, "Caps_Lock")
        until(self.ctx, "[guest] third person and walking before the save", lambda: player_state(self.ctx, "guest"),
              lambda row: differences(row, VIEW), 5, setup=True)

    def guest_is_blessed_and_hurt(self):
        for line in (f"player.cast {BLESSING:X} player left", "player.setav healrate 0", "player.damageav health 40"):
            self.ctx.console_on("client", line)

    def players_choose_favorites(self):
        """The guest: Flames on 1 and an iron sword on 3. The host: Healing on 2."""
        ctx = self.ctx
        ctx.console_on("client", f"player.additem {IRON_SWORD:X} 1")
        with observing("staging the players' favorites"):
            stage_favorites(ctx, "client", [(FLAMES, 0), (IRON_SWORD, 2)])
            stage_favorites(ctx, "", [(HEALING, 1)])
        check(ctx, "[guest] personal state before F5", player_state(ctx, "guest"),
              lambda row: join.saved_settings(row, dict(GUEST, **VIEW, **HURT)), setup=True)
        check(ctx, "[host] Healing bound to 2 before F5", player_state(ctx, "host"),
              lambda row: differences(row, HOST), setup=True)

    def expect_host_keeps_guest_sword(self):
        """The host's record holds the sword together with its hotkey."""
        ctx = self.ctx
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

    def host_quickloads(self):
        self.ctx.host_loads_party(quick=True)

    def expect_both_restored(self):
        self._expect_guest("quickload", dict(GUEST, **VIEW, **HURT))
        check(self.ctx, "[host] keeps Healing bound to 2 after quickload", player_state(self.ctx, "host"),
              lambda row: differences(row, HOST))

    def guest_presses_flames_key(self):
        check(self.ctx, "guest hands before pressing the restored key", hands(self.ctx),
              lambda held: ["Flames already equipped"] if held[0] == FLAMES else [], setup=True)
        guest_key(self.ctx, "1")

    def expect_flames_beside_axe(self):
        until(self.ctx, "[guest] holds Flames in the left hand and the axe in the right",
              lambda: dict(hands=hands(self.ctx)), lambda row: differences(row, dict(hands=HANDS)), 5)

    def guest_rejoins(self):
        """Back in its solo game after the drop, the guest returns as the character it played, which the host kept."""
        key = self.ctx.player_record("client").get("key")
        self.ctx.disconnect_client()
        self.ctx.joins_picking("returns with its own favorites and effects", "kept", key=key)

    def expect_guest_kept_favorites_and_blessing(self):
        self._expect_guest("rejoin", GUEST)

    def _expect_guest(self, when, expected):
        ctx = self.ctx
        state = until(ctx, f"[guest] favorite spells after {when}", lambda: player_state(ctx, "guest"),
                      lambda row: differences(row, {"favorite_spells": GUEST["favorite_spells"]}), 5)
        check(ctx, f"[guest] own settings after {when}", state, lambda row: join.saved_settings(row, expected))


def player_state(ctx, game):
    with observing(f"[{game}] personal settings"):
        return ctx.player_command(game, {"cmd": "player_state"})


def hands(ctx):
    with observing("guest's equipped hands"):
        reply = ctx.player_command("client", {"cmd": "actor", "actor": 0x14})
        state = field(field(reply, "actor", dict), "state", dict)
        return ids(state.get("hands"), "hands", 2)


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
