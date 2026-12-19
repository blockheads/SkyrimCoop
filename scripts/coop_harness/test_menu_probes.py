"""Menu observation and user-input checks with scripted RPC replies, without a running game."""
import unittest
from pathlib import Path
from unittest.mock import MagicMock, Mock, call, patch

from .actions import play_verbs
from .actions.play_verbs import PlayerVerbs
from .actions.session import SessionActions
from .common import ACTIVATE_KEY, ENTER_KEY, FLAMES, IRON_SWORD, QUANTITY_PROMPT, TAB_KEY, TYPED_KEYS
from .errors import Inconclusive, TestFailure as Failure
from .actions import menus
from .actions import personal_state
from .scenarios.world.host_map_keeps_world_running import player_reads_both_maps


def wait(label, observe, timeout, *, explain=None, **kwargs):
    for _ in range(3):
        if result := observe():
            return result
    raise Failure(f"Timed out after {timeout}s: {label} {explain() if explain else ''}")


class MenuProbes(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=Failure, wait_for=wait, cleanup_errors=[])
        self.ctx.menu_flags.side_effect = lambda game, name: PlayerVerbs.menu_flags(self.ctx, game, name)
        self.rpc = self.ctx.game.return_value.rpc

    def loot(self, alpha):
        """One take from an open chest of five, with the quantity slider reading `alpha`."""
        ctx, left = self.ctx, iter([5, 0, 0])
        ctx.verb_trace = MagicMock()
        ctx.verb_trace.return_value.__enter__.return_value = Mock(entries=[], dir=Path("."))
        ctx.resolve.return_value = 71
        ctx.menus.return_value = set()
        ctx.container_items.side_effect = lambda *_: {15: next(left)}
        ctx.player_command.return_value = dict(name="Gold")
        ctx.menu_var.side_effect = lambda game, menu, path: alpha if path == QUANTITY_PROMPT else 2
        ctx.tap_key.reset_mock()
        with patch.object(play_verbs, "trace_summary", return_value={}):
            PlayerVerbs.loot(ctx, "client", "chest", "Gold")

    def test_a_take_confirms_only_a_prompt_it_could_read(self):
        for alpha, keys in ((0.0, [ACTIVATE_KEY]), (100.0, [ACTIVATE_KEY, ENTER_KEY])):
            with self.subTest(alpha=alpha):
                self.loot(alpha)
                self.assertEqual(self.ctx.tap_key.call_args_list, [call("client", key) for key in keys])
        for alpha in (None, "undefined", True):
            with self.subTest(alpha=alpha), self.assertRaisesRegex(Inconclusive, "quantity prompt after 2s"):
                self.loot(alpha)
            self.assertEqual(self.ctx.tap_key.call_args_list, [call("client", ACTIVATE_KEY)])

    def test_busy_snapshot_defers_but_a_closed_menu_and_a_refusal_are_distinct(self):
        closed = dict(ok=True, flags=None, pauses=0, first_person_hidden=False)
        self.rpc.side_effect = [dict(ok=False, busy=True), closed, dict(ok=False, error="no UI")]
        self.assertEqual(self.ctx.menu_flags("", "MapMenu"), closed)
        with self.assertRaisesRegex(Failure, "no UI"):
            self.ctx.menu_flags("", "MapMenu")
        self.assertEqual(self.rpc.call_args_list, [call({"cmd": "menu_flags", "name": "MapMenu"})] * 3)

    def test_lockpicking_waits_for_native_3d_and_rejects_close_or_no_build(self):
        opened = dict(ok=True, flags=0, lockpick_built=False)
        self.rpc.side_effect = [opened, dict(opened, lockpick_built=True)]
        PlayerVerbs.wait_for_lockpick(self.ctx, "client")
        self.assertEqual(self.rpc.call_count, 2)
        for state in (dict(opened, flags=None, lockpick_built=None), opened):
            self.rpc.side_effect = None
            self.rpc.return_value = state
            with self.assertRaises(Failure) as caught:
                PlayerVerbs.wait_for_lockpick(self.ctx, "")
            self.assertEqual(caught.exception.outcome["why"], "lock_not_built")
        self.ctx.player_command.assert_not_called()

    def test_pause_counter_and_each_freeze_bit_fail_even_if_stamina_recovers(self):
        self.ctx.menus.return_value = {"Journal Menu"}
        self.ctx.game_state.return_value = {"time": {"hour": 12}}
        for flags, pauses in ((0, 1), (1, 0), (0x20, 0), (0x1000000, 0)):
            self.ctx.player_snapshot.side_effect = [{"values": {"stamina": v}} for v in (10, 60)]
            self.rpc.return_value = dict(ok=True, flags=flags, pauses=pauses)
            with self.assertRaisesRegex(Failure, "still pauses"):
                menus.assert_live(self.ctx, "", "Journal Menu")

    @patch.object(menus, "assert_live")
    def test_map_needs_a_real_model_before_and_after_the_camera_switch(self, live):
        self.ctx.takes_input.return_value = True
        self.ctx.player_command.side_effect = [{"state": state} for state in (9, 0, 0, 0, 0, 0)]
        self.rpc.side_effect = [dict(ok=True, first_person_hidden=hidden) for hidden in (None, False, True, None, False)]
        self.ctx.map_status.side_effect = [dict(local_map=True, local_map_ready=True),
                                           dict(local_map=False, map_ready=True)]
        self.ctx.game.return_value.read_status.side_effect = [
            dict(menus=["MapMenu"]), dict(menus=["MapMenu"]), dict(menus=[])]
        self.ctx.menus.side_effect = [{"MapMenu"}, set()]
        player_reads_both_maps(self.ctx, "")
        self.assertEqual(self.ctx.tap_key.call_args_list, [
            call("", TYPED_KEYS["f"][0]), call("", 0x26), call("", 0x26), call("", TAB_KEY)])
        self.assertEqual(live.call_count, 2)
        self.assertEqual(self.rpc.call_count, 5)
        self.assertEqual(self.ctx.cleanup_errors, [])

    @patch.object(menus, "assert_live")
    def test_guest_difficulty_attempt_must_leave_both_fields_unchanged_immediately(self, _live):
        self.ctx.menus.return_value = set()
        self.ctx.difficulty.side_effect = lambda game: SessionActions.difficulty(self.ctx, game)
        for actual in (dict(difficulty=1, preference=0), dict(difficulty=0, preference=1)):
            self.ctx.player_command.side_effect = [dict(difficulty=0), actual]
            menu = menus.Journal(self.ctx, "client", "Journal Menu")
            menu.try_other_difficulty()
            with self.assertRaisesRegex(Failure, "difficulty"):
                menu.expect_host_difficulty()
            self.assertEqual(self.ctx.player_command.call_args_list[-2:], [
                call("host", {"cmd": "difficulty"}), call("client", {"cmd": "difficulty", "value": 1})])

    def test_stage_before_opening_then_close_favorites_through_input(self):
        self.ctx.takes_input.side_effect = [True, False, True]
        self.ctx.menus.side_effect = [set(), {"FavoritesMenu"}]
        personal_state.stage_favorites(self.ctx, "client", [(FLAMES, 0), (IRON_SWORD, 2)])
        self.assertEqual(self.ctx.method_calls, [
            call.takes_input("client"),
            call.player_command("client", {"cmd": "favorite", "form": FLAMES, "hotkey": 0}),
            call.player_command("client", {"cmd": "favorite", "form": IRON_SWORD, "hotkey": 2}),
            call.tap_key("client", TYPED_KEYS["q"][0]), call.menus("client"), call.menus("client"),
            call.tap_key("client", TAB_KEY), call.takes_input("client"), call.takes_input("client")])

    def test_restored_hotkey_needs_an_observed_transition_with_the_other_hand_preserved(self):
        def held(left, right=0x13790):
            return {"actor": {"state": {"hands": [left, right]}}}
        self.ctx.takes_input.return_value = True
        players = personal_state.PersonalStates(self.ctx)
        with patch.object(personal_state, "WINDOWS", False):
            self.ctx.player_command.return_value = held(FLAMES)
            with self.assertRaisesRegex(Failure, "already equipped"):
                players.guest_presses_flames_key()
            self.ctx.hold_key.assert_not_called()
            self.ctx.player_command.side_effect = [held(0), held(0), held(FLAMES)]
            players.guest_presses_flames_key()
            players.expect_flames_beside_axe()
            self.ctx.hold_key.assert_called_once_with("client", "1", 0.1)
        with patch.object(personal_state, "WINDOWS", True):
            self.ctx.player_command.side_effect = [held(0)] + [held(FLAMES, 0)] * 3
            players.guest_presses_flames_key()
            with self.assertRaisesRegex(Failure, "Timed out"):
                players.expect_flames_beside_axe()
            self.ctx.tap_key.assert_called_once_with("client", TYPED_KEYS["1"][0])
