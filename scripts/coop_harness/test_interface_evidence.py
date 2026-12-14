"""Replay native keyboard, chat and map readings without input devices or a display."""
import unittest
from unittest.mock import call, patch

from .actions.interface import InterfaceActions, wait_menu, wait_pin
from .checks import Missing, interface, markers
from .common import QUICK_MAP_KEY, SHIFT_KEY, WEAPON_DRAWN, WEAPON_SHEATHED
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios import input as keyboard, interface as chat, party_markers
from .test_join_evidence import offline


class InputEvidence(unittest.TestCase):
    def test_r_is_pressed_once_per_transition_and_the_original_copy_must_sheathe(self):
        for last in (41, 42):
            ctx = offline()
            ctx.local_player.return_value = dict(equipping=False, unequipping=False)
            ctx.weapon_state.side_effect = [WEAPON_SHEATHED, WEAPON_DRAWN, WEAPON_SHEATHED]
            ctx.other_player.side_effect = [41, last]
            ctx.game.return_value.read_status.side_effect = [
                dict(actors={"41": dict(weapon_drawn=True)}), dict(actors={str(last): dict(weapon_drawn=False)})]
            if last == 41:
                keyboard.scenario_input_keyboard_draw(ctx)
            else:
                with self.assertRaisesRegex(TestFailure, "replaced"):
                    keyboard.scenario_input_keyboard_draw(ctx)
            self.assertEqual(ctx.key_on.call_args_list, [call("", "r")] * 2)
            self.assertFalse(ctx.cleanup_errors)

    def test_one_missing_frame_does_not_leave_shift_down_or_mask_a_crash(self):
        ctx = offline()
        ctx.held_a_frame.side_effect = GameCrash("crash")
        ctx.key.side_effect = [None, None, OSError("release"), None]
        with self.assertRaises(GameCrash):
            InterfaceActions.tap_key(ctx, "guest", 12, shift=True)
        self.assertEqual(ctx.key.call_args_list, [call("guest", key, down) for key, down in
                         ((SHIFT_KEY, True), (12, True), (12, False), (SHIFT_KEY, False))])
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["release"])

    def test_delivery_gap_does_not_repeat_enter_and_cancelled_echo_cannot_settle_away(self):
        ctx = offline()
        line = dict(speaker="Rin:", text="hello", system=False, perished=False)
        ctx.chat.side_effect = [dict(lines=None), dict(lines=[line]), dict(lines=[line])]
        chat._exchange(ctx, "client", "Rin", "hello", "discard")
        ctx.say.assert_called_once_with("client", "hello")
        ctx.chat.side_effect = [dict(lines=[line, dict(line, text="discard")]), dict(lines=[line])]
        with self.assertRaisesRegex(TestFailure, "abandoned"):
            chat._exchange(ctx, "client", "Rin", "hello", "discard")
        self.assertEqual(ctx.chat.call_count, 4)
        self.assertFalse(interface.typed_in_place(dict(before=[0, 0, 0], after=[0, 3, 4])))
        self.assertTrue(interface.typed_in_place(dict(before=[0, 0, 0], after=[1, 3, 4])))

    def test_missing_live_menus_never_prove_closure_and_teardown_can_still_probe(self):
        ctx = offline()
        game = ctx.game.return_value
        game.read_status.return_value = None
        self.assertEqual(InterfaceActions.menus(ctx, "guest"), set())
        with self.assertRaises(Inconclusive):
            InterfaceActions.menus(ctx, "guest", required=True)
        with self.assertRaises(Inconclusive):
            wait_menu(ctx, "guest", "MapMenu", False, 5)
        game.read_status.side_effect = [None, dict(menus=["MapMenu"]), dict(menus=[])]
        self.assertEqual(wait_menu(ctx, "guest", "MapMenu", False, 5), [])
        self.assertEqual(ctx.samples[-1]["polls"], 3)

    def test_cursor_moves_from_last_reply_even_when_first_status_is_lost(self):
        ctx = offline()
        ctx.game_state.side_effect = [dict(cursor=[0, 0]), {}, dict(cursor=[11, 8]), dict(cursor=[20, 20])]
        InterfaceActions.move_cursor(ctx, "", (20, 20))
        self.assertEqual(ctx.player_command.call_args_list,
                         [call("", dict(cmd="mouse", dx=20, dy=20)), call("", dict(cmd="mouse", dx=9, dy=12))])
        self.assertEqual(ctx.game_state.call_count, 4)


class MarkerEvidence(unittest.TestCase):
    def test_remembered_local_view_uses_the_ready_poll_to_choose_l(self):
        ctx = offline()
        live = dict(session=dict(world_ready=True), player_id=1, player=dict(has_3d=True), kill_camera=False)
        ctx.game.return_value.read_status.side_effect = [dict(live, menus=[]), *[dict(menus=["MapMenu"])] * 3]
        ctx.map_status.side_effect = [dict(local_map=True, local_map_ready=False),
                                      dict(local_map=True, local_map_ready=True), dict(local_map=False, map_ready=True)]
        InterfaceActions.open_world_map(ctx, "client")
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", QUICK_MAP_KEY), call("client", 0x26)])
        self.assertEqual(ctx.map_status.call_count, 3)

    def test_native_pin_absence_needs_a_valid_map_and_matching_needs_both_world_and_distance(self):
        pin = dict(world=4, position=[0, 0, 0])
        self.assertFalse(markers.pin(dict(pin=dict(pin, position=[1.99, 0, 0])), True, pin))
        self.assertEqual(len(markers.pin(dict(pin=dict(world=5, position=[0, 0, 2])), True, pin)), 2)
        ctx = offline()
        ctx.map_status.return_value = dict(players=[], map_ready=False)
        with self.assertRaises(Inconclusive):
            wait_pin(ctx, "", False)
        ctx.map_status.return_value = dict(players=[dict(id=2)])
        wait_pin(ctx, "", False)
        with self.assertRaisesRegex(TestFailure, "no marker"):
            wait_pin(ctx, "", True, pin)

    def test_world_label_failure_saves_the_last_sample_without_a_fourth_movie_read(self):
        ctx = offline()
        values = {".textField.text": "Wrong", "._visible": False, ".TextClip._visible": 0, ".TextClip._alpha": 50}
        ctx.menu_var.side_effect = lambda game, menu, path: values.get(path.removeprefix("pin"), 0)
        with patch.object(party_markers, "evidence") as capture, self.assertRaisesRegex(TestFailure, "Wrong"):
            party_markers._label(ctx, "", "Ana", "pin", "world-map", local=False)
        captured = capture.call_args.args[-1]
        self.assertEqual(ctx.menu_var.call_count, 3 * len(captured))
        sample = ctx.samples[-1]
        self.assertEqual(len(sample["differences"]), 4)
        self.assertEqual(sample["differences"], markers.named(sample["row"], "Ana"))
        self.assertEqual(captured["pin.textField.text"], sample["row"]["name"])
        self.assertFalse(markers.named(dict(name="Ana", visible=True, text_visible=1, text_alpha=100), "Ana"))

    def test_pin_motion_and_fade_require_every_measured_axis_and_alpha(self):
        row = dict(before=dict(x=0, y=1), after=dict(x=0.01, y=1))
        self.assertTrue(markers.followed(row))
        row["after"]["y"] = 1.1
        self.assertFalse(markers.followed(row))
        row["after"]["x"] = None
        with self.assertRaises(Missing):
            markers.followed(row)
        self.assertEqual(len(markers.local_ready(dict(ready=False, alpha=98, parent_alpha=0))), 3)
        self.assertFalse(markers.local_ready(dict(ready=True, alpha=100, parent_alpha=100)))

    def test_compass_uses_each_games_actual_slot_and_the_enemy_watch_preserves_crashes(self):
        ctx = offline()
        ctx.map_status.side_effect = [dict(compass_start=i, compass_frame=17, compass_count=1, players=[dict(id=i)])
                                      for i in (0, 3)]
        ctx.menu_var.side_effect = [17, 0, 90, 1] * 2
        with patch.object(party_markers, "evidence") as save:
            party_markers.compass(ctx)
        self.assertEqual(ctx.map_status.call_count, 2)
        for index, receipt in zip((0, 3), save.call_args_list, strict=True):
            self.assertIn(f"CompassMarkerList.{index}.movie", next(iter(receipt.args[-1])))
        self.assertEqual(len(markers.compass(dict(ctx.samples[0]["row"], frame=9, scale=0, alpha=0))), 3)
        ctx.compass_enemies.side_effect = GameCrash("lost game")
        with self.assertRaises(GameCrash):
            InterfaceActions.expect_compass_enemies(ctx)
