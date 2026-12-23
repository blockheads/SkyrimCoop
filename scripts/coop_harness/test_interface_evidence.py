"""Replay native keyboard and map readings without input devices or a display."""
import unittest
from functools import partial
from unittest.mock import call, patch

from .actions.dialogue import DialogueActions
from .actions.input import InputActions
from .actions.interface import InterfaceActions, wait_pin
from .actions.inventory import wait_menu
from .actions.menus import OpenMenu
from .checks import Missing, markers
from .common import LAYOUT, ON_GROUND, QUICK_MAP_KEY, SHIFT_KEY, TWEEN_MENU_KEY
from .errors import GameCrash, Inconclusive, TestFailure
from .offline import Failed, offline
from .actions import hud, interface, keyboard, party_markers


class InputEvidence(unittest.TestCase):
    def test_a_blocked_side_of_a_named_reference_gives_way_to_a_clear_one(self):
        ctx = offline()
        ctx.resolve.return_value = 0xFF001234
        ctx.player_command.return_value = dict(bearing=180)
        ctx.local_player.return_value = dict(character_state=ON_GROUND)
        ctx.graph_bools.return_value = dict(bInJumpState=False)
        # The second status reply is lost: the wait reads again.
        ctx.game.return_value.read_status.side_effect = [
            row and dict(frames=dict(frames=row)) for row in (1, None, 10, 11, 20, 21, 22)]
        self.assertEqual(InputActions.place_before(ctx, "client", "horse", 90, bearing=90), dict(bearing=180))
        ctx.player_command.assert_called_once_with(
            "client", {"cmd": "place", "target": 0xFF001234, "distance": 90, "bearing": 90})
        InputActions.place_before(ctx, "client", "horse", 90, bearing=180, rise=50)
        self.assertEqual(ctx.player_command.call_args.args[1]["rise"], 50)
        for blocked, verdict in ((TestFailure("no clear spot"), Inconclusive), (GameCrash("crash"), GameCrash)):
            ctx.player_command.side_effect = blocked
            with self.assertRaises(verdict):
                InputActions.place_before(ctx, "client", "horse", 90)

    def test_r_waits_for_the_last_draw_to_play_out_and_is_pressed_once(self):
        ctx = offline()
        ctx.local_player.side_effect = [dict(equipping=True, unequipping=False), {},
                                        dict(equipping=False, unequipping=False)]
        keyboard.press_r(ctx, "host")
        ctx.key_on.assert_called_once_with("host", "r")
        for hands, error in ((dict(equipping=True, unequipping=False), TestFailure), ({}, Inconclusive)):
            ctx = offline()
            ctx.local_player.side_effect = None
            ctx.local_player.return_value = hands
            with self.subTest(hands=hands), self.assertRaises(error):
                keyboard.press_r(ctx, "host")
            ctx.key_on.assert_not_called()

    def test_one_missing_frame_does_not_leave_shift_down_or_mask_a_crash(self):
        ctx = offline()
        ctx.held_a_frame.side_effect = GameCrash("crash")
        ctx.key.side_effect = [None, None, OSError("release"), None]
        with self.assertRaises(GameCrash):
            InterfaceActions.tap_key(ctx, "guest", 12, shift=True)
        self.assertEqual(ctx.key.call_args_list, [call("guest", key, down) for key, down in
                         ((SHIFT_KEY, True), (12, True), (12, False), (SHIFT_KEY, False))])
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["release"])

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
        # The same point of the layout, in a window as large and in one half its size.
        for window in (LAYOUT, (640, 360)):
            ctx = offline()
            ctx.window.return_value = window
            ctx.layout_scale = partial(InterfaceActions.layout_scale, ctx)
            ctx.cursor = partial(InterfaceActions.cursor, ctx)
            pixel = window[0] / LAYOUT[0]
            ctx.game_state.side_effect = [dict(cursor=[0, 0]), {}, dict(cursor=[11 * pixel, 8 * pixel]),
                                          dict(cursor=[20 * pixel, 20 * pixel])]
            with self.subTest(window=window):
                InterfaceActions.move_cursor(ctx, "", (20, 20))
                self.assertEqual(ctx.player_command.call_args_list,
                                 [call("", dict(cmd="mouse", dx=20, dy=20)), call("", dict(cmd="mouse", dx=9, dy=12))])
                self.assertEqual(ctx.game_state.call_count, 4)

    def test_closing_the_map_presses_tab_once_and_waits_for_control(self):
        clear = dict(session=dict(world_ready=True), player_id=1, player=dict(has_3d=True), menus=["HUD Menu"],
                     kill_camera=False)
        mapped = dict(clear, menus=["HUD Menu", "MapMenu"])
        for rows, verdict in (([mapped, clear], None), ([mapped] * 9, "FAIL"), ([None] * 9, "INCONCLUSIVE")):
            ctx = offline()
            ctx.game.return_value.read_status.side_effect = rows
            with self.subTest(verdict=verdict):
                if verdict is None:
                    interface._close_map(ctx, "guest")
                else:
                    with self.assertRaisesRegex(TestFailure, "the map is closed") as caught:
                        interface._close_map(ctx, "guest")
                    self.assertEqual(caught.exception.verdict, verdict)
                ctx.tap_key.assert_called_once_with("guest", TWEEN_MENU_KEY)

    def test_a_menu_that_closes_on_its_own_takes_no_key(self):
        for menus, verdict in (([], None), (["BarterMenu"], "FAIL"), (None, "INCONCLUSIVE")):
            ctx = offline()
            ctx.game.return_value.read_status.return_value = dict(menus=menus)
            menu = OpenMenu(ctx, "guest", "BarterMenu")
            with self.subTest(menus=menus):
                if verdict is None:
                    menu.expect_closed()
                else:
                    with self.assertRaisesRegex(TestFailure, "closes on its own") as caught:
                        menu.expect_closed()
                    self.assertEqual(caught.exception.verdict, verdict)
            ctx.tap_key.assert_not_called()

    def test_actor_and_quest_readouts_keep_a_missing_value_missing(self):
        ctx = offline()
        ctx.actor_state.side_effect = [dict(mod=dict(package_type=2, subtitle="Yes?"))] * 2 + [{}, {}]
        for package, subtitle in ((2, "Yes?"), (None, "")):
            self.assertEqual(DialogueActions.package_type(ctx, "guest", 7), package)
            self.assertEqual(DialogueActions.subtitle(ctx, "guest", 7), subtitle)
        ctx.game.return_value.rpc.side_effect = [dict(current_stage=40), None]
        self.assertEqual([DialogueActions.quest_stage(ctx, "", 9) for _ in range(2)], [40, None])


class MarkerEvidence(unittest.TestCase):
    def test_remembered_local_view_uses_the_ready_poll_to_choose_l(self):
        ctx = offline()
        live = dict(session=dict(world_ready=True), player_id=1, player=dict(has_3d=True), kill_camera=False)
        ctx.game.return_value.read_status.side_effect = [dict(live, menus=[]), *[dict(menus=["MapMenu", "Cursor Menu"])] * 3]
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
        with self.assertRaisesRegex(Failed, "no marker"):
            wait_pin(ctx, "", True, pin)

    def test_world_label_failure_saves_the_last_sample_without_a_fourth_movie_read(self):
        ctx = offline()
        values = {".textField.text": "Wrong", "._visible": False, ".TextClip._visible": 0, ".TextClip._alpha": 50}
        ctx.menu_var.side_effect = lambda game, menu, path: values.get(path.removeprefix("pin"), 0)
        with patch.object(party_markers, "evidence") as capture, self.assertRaisesRegex(Failed, "Wrong"):
            party_markers._label(ctx, "host", "Ana", "pin", "world-map", local=False)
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

    def test_compass_uses_each_games_actual_slot(self):
        ctx = offline()
        ctx.player_copy.return_value = 41
        ctx.map_status.side_effect = [dict(compass_start=i, compass_frame=17, compass_count=1, players=[dict(id=i)])
                                      for i in (0, 3)]
        ctx.menu_var.side_effect = [17, 0, 90, 1] * 2
        trip = party_markers.PartyTrip(ctx)
        with patch.object(party_markers, "evidence") as save:
            trip.expect_on_compass("host")
            trip.expect_on_compass("guest")
        self.assertEqual(ctx.face.call_args_list, [call("host", 41), call("guest", 41)])
        self.assertEqual(ctx.map_status.call_count, 2)
        for index, receipt in zip((0, 3), save.call_args_list, strict=True):
            self.assertIn(f"CompassMarkerList.{index}.movie", next(iter(receipt.args[-1])))
        self.assertEqual(len(markers.compass(dict(ctx.samples[0]["row"], frame=9, scale=0, alpha=0))), 3)

    def test_the_pin_has_to_follow_one_step_while_the_map_stays_open(self):
        for after, passes in ((5, True), (0, False)):
            ctx = offline()
            ctx.menu_var.side_effect = [0, 0] + [after, 0] * 3
            world = party_markers.PartyMap(ctx, "host", dict(id=2, name="Ana"), "Riverwood")
            with self.subTest(after=after):
                if passes:
                    world.expect_pin_follows("guest")
                else:
                    with self.assertRaisesRegex(Failed, "map pin movement"):
                        world.expect_pin_follows("guest")
            ctx.hold_key.assert_called_once_with("guest", "d", 0.6)
            ctx.tap_key.assert_not_called()

    def test_both_maps_close_and_the_party_goes_home_after_a_failure(self):
        ctx = offline()
        ctx.menus.side_effect = [{"MapMenu"}, GameCrash("guest")]
        with (patch.object(party_markers, "wait_menu"), self.assertRaisesRegex(TestFailure, "no name"),
              party_markers.party_trip(ctx)):
            raise TestFailure("no name")
        ctx.tap_key.assert_called_once_with("host", party_markers.TAB_KEY)
        ctx.map_trip.assert_called_once_with("QASmoke")
        self.assertEqual([str(error) for error in ctx.cleanup_errors], ["guest"])

    def test_second_pin_follows_a_players_removal_on_both_maps(self):
        from .scenarios.world import map_marker_reaches_everyone

        ctx = offline()
        ctx.menus.return_value = set()
        point = dict(world=60, position=[1, 2, 3])
        events = []
        ctx.place_map_marker.side_effect = lambda who: events.append(("place", who)) or point
        ctx.remove_map_marker.side_effect = lambda who: events.append(("remove", who))
        ctx.player_command.side_effect = lambda who, cmd: events.append((cmd["cmd"], who))

        def observe(game, who, present, placed=None, *, setup=False):
            if not setup:
                events.append(("shown" if present else "gone", who))

        with patch.object(hud, "wait_pin", observe):
            map_marker_reaches_everyone.run(ctx)
        clears = [("clear_map_marker", "host"), ("clear_map_marker", "guest")]
        self.assertEqual(events, clears + [
            ("place", "guest"), ("shown", "host"),
            ("remove", "host"), ("gone", "guest"),
            ("place", "host"), ("shown", "guest"),
            ("remove", "guest"), ("gone", "host"),
        ] + clears)
        self.assertFalse(ctx.cleanup_errors)

    def test_the_shared_pin_is_compared_with_its_placer_and_cleared_for_both(self):
        here, elsewhere = dict(world=4, position=[0, 0, 0]), dict(world=4, position=[50, 0, 0])
        ctx = offline()
        ctx.menus.return_value = set()
        ctx.place_map_marker.return_value = here
        players = [dict(id=2)]
        ctx.map_status.side_effect = [dict(players=players, pin=here), *[dict(players=players, pin=elsewhere)] * 3,
                                      dict(players=players), dict(players=players)]
        with self.assertRaisesRegex(Failed, "50.000 units from placement"), hud.shared_map_pin(ctx) as pin:
            pin.place("guest")
            pin.expect_shown("host")
            pin.expect_shown("host")
        self.assertEqual(ctx.player_command.call_args_list, [call(who, dict(cmd="clear_map_marker"))
                                                             for who in ("host", "guest")])
        self.assertEqual(ctx.map_trip.call_args_list, [call("Riverwood"), call("QASmoke")])
        self.assertFalse(ctx.cleanup_errors)
