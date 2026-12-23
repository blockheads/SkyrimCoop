"""Replay steering, poses, jumps, sneaking, furniture and clip loads from the player and copy."""
import math
import unittest
from unittest.mock import Mock, call, patch

from .checks import Missing, furniture, movement, stealth
from .common import IN_FURNITURE, LYDIA, ON_GROUND
from .errors import GameCrash, Inconclusive, TestFailure
from .actions import clip_loads, furniture as work, locomotion, stealth as sneaks, town
from .offline import Failed, offline, polls
from .scenarios.movement import copy_poses_every_frame_guest, sneak_client_player


def sneaking(form, state, frame):
    return dict(frames=dict(frames=frame), actors={str(form): dict(other_player=True, has_3d=True)},
                world={str(form): dict(state=dict(sneaking=state))})


class MovementEvidence(unittest.TestCase):
    def test_only_a_nearby_high_process_copy_facing_the_sneaker_is_a_control(self):
        row = dict(high=True, player=[0, 300, 1], copy=[0, 0, 2], rotation=[0, 0, math.tau])
        self.assertFalse(stealth.watching(row))
        wrong = dict(row, high=False, player=[0, 400, 0], rotation=[0, 0, 0.5])
        self.assertEqual(len(stealth.watching(wrong)), 3)
        with self.assertRaises(Missing):
            stealth.watching(dict(row, rotation=[0, 0, math.nan]))

    def test_eye_and_other_player_source_are_independent(self):
        eye = dict(level=-1, sources=[dict(other_player=True, not_on_meter=True)])
        self.assertFalse(stealth.hidden_eye(eye, watching=True))
        eye["level"] = 0
        eye["sources"][0]["not_on_meter"] = False
        self.assertEqual(len(stealth.hidden_eye(eye, watching=True)), 2)
        with self.assertRaises(Missing):
            stealth.hidden_eye(dict(level=-1), watching=True)
        self.assertIn("detection level", " ".join(stealth.hidden_eye(dict(level=0), watching=True)))

    def test_sightline_uses_one_status_and_does_not_mix_knowledge_across_polls(self):
        ctx = offline()
        ctx.player_copy.return_value = 51
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, high=False, not_on_meter=True), dict(ok=True, high=True),
                                                 dict(ok=True, high=True)]
        ctx.game.return_value.read_status.return_value = dict(player=dict(position=[0, 10, 0]),
            actors={"51": dict(actual=[0, 0, 0], rotation=[0, 0, 0])})
        with self.assertRaisesRegex(Inconclusive, "left out of the stealth eye"):
            sneaks.expect_unseen_by_other(ctx, "guest")
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)

    def test_both_players_stand_up_after_a_failure_even_if_one_cannot(self):
        ctx = offline()
        ctx.sneak.side_effect = [None, None, OSError("host"), None]
        with self.assertRaises(GameCrash), sneaks.sneaking(ctx, "host", "guest"):
            raise GameCrash("crash")
        self.assertEqual(ctx.sneak.call_args_list, [call("host", True), call("guest", True),
                                                    call("host", False), call("guest", False)])
        self.assertEqual([str(error) for error in ctx.cleanup_errors], ["host"])

    def sneaker(self, *readings):
        ctx = offline()
        ctx.player_copy.return_value = 41
        ctx.other_player.side_effect = lambda actors: next((int(form) for form in actors), None)
        ctx.game.return_value.read_status.side_effect = list(readings)
        return ctx, sneaks.WatchedSneaker(ctx, "guest")

    def test_the_original_copy_follows_sneak_both_ways(self):
        ctx, guest = self.sneaker(sneaking(41, False, 1), sneaking(41, True, 2), sneaking(41, False, 3))
        guest.expect_copy_sneaks()
        guest.expect_copy_stands()
        for wrong in (sneaking(42, True, 1), dict(sneaking(41, True, 1), actors={}), sneaking(41, False, 1)):
            ctx, guest = self.sneaker(*[wrong] * 3)
            with self.subTest(wrong=wrong), self.assertRaises(Failed) as failure:
                guest.expect_copy_sneaks()
            self.assertNotIsInstance(failure.exception, Inconclusive)
        ctx, guest = self.sneaker(*[sneaking(41, None, 1)] * 3)
        with self.assertRaises(Inconclusive):
            guest.expect_copy_sneaks()

    def test_one_frame_of_standing_fails_the_hold_and_a_lost_reply_does_not_end_it(self):
        ctx, guest = self.sneaker(sneaking(41, True, 10), sneaking(41, True, 11), None, sneaking(41, True, 71))
        with patch.object(sneaks, "monotonic", side_effect=[0, 0.2, 1.1]):
            guest.expect_copy_keeps_sneaking()
        ctx, guest = self.sneaker(sneaking(41, True, 10), sneaking(41, False, 30), sneaking(41, True, 71))
        with self.assertRaisesRegex(Failed, "stopped sneaking") as failure:
            guest.expect_copy_keeps_sneaking()
        self.assertNotIsInstance(failure.exception, Inconclusive)

    def test_fast_frames_do_not_shorten_the_sneak_or_prevent_cleanup_on_failure(self):
        readings = [sneaking(41, True, f) for f in (1, 2, 70)] + [sneaking(41, False, 75)]
        ctx, _ = self.sneaker(*readings)
        with patch.object(sneaks, "monotonic", side_effect=[0, 0.5, 0.6]), self.assertRaisesRegex(Failed, "stopped sneaking"):
            sneak_client_player.run(ctx)
        self.assertEqual(ctx.sneak.call_args_list, [call("guest", True), call("guest", False)])

    def test_delayed_strafe_and_late_graph_flip_use_the_same_turn(self):
        def frames(who, delay, late):
            return [dict(kind="pos", who=who, game=who, pos=[-abs(i - 45) * 5, 0, 0], time=i / 60 + delay,
                         yaw=0, dt=1000 / 60, floats={"Direction": 0.25 if i <= 45 + late else 0.75})
                    for i in range(90)]

        def observe(late):
            entries = frames("owner", 0, 0) + frames("copy", 0.12, late)
            owner, yaw = movement.strafe_path(entries, "owner", "owner")
            copy, _ = movement.strafe_path(entries, "copy", "copy", yaw)
            fit = movement.compare_strafe(owner, copy)
            self.assertEqual(fit["delay"], 0.12)
            return movement.strafe_summary(entries, owner, copy, "copy", "owner", yaw, fit)

        self.assertFalse(movement.strafe(observe(0)))
        late = observe(3)
        self.assertEqual(late["lags"], [50])
        self.assertEqual(len(movement.strafe(dict(late, stutters=[[1, 300, 600]]))), 2)
        self.assertEqual(len(movement.strafe(observe(-6))), 1)
        for lags, fine in (([-66, -25, 0], True), ([-60, -50], False), ([-100, 0, 0, 0], False)):
            self.assertEqual(not movement.strafe(dict(late, lags=lags)), fine, lags)
        for gap in (dict(lags=[]), dict(lags=[16], judged=29), dict(tracking=None)):
            with self.assertRaises(Missing):
                movement.strafe(dict(late, **gap))

    def test_an_empty_alignment_cannot_beat_a_real_nonzero_error(self):
        fit = movement.compare_strafe([(0, 0), (0.02, 2)], [(0.01, 3)])
        self.assertEqual(fit["worst"], 2)
        self.assertIsNone(movement.compare_strafe([(0, 0), (1, 1)], [(2, 2)]))

    def test_pose_hold_threshold_requires_every_leg_a_real_sprint_and_enough_drawn_frames(self):
        legs = {name: dict(speed=350) for name in movement.COURSE}
        legs["sprint"] = dict(speed=500)
        row = dict(legs=legs, copy=dict(frames=200, held=0.015))
        self.assertFalse(movement.poses(row))
        for gap in (dict(legs=dict(legs, curve=None)), dict(legs=dict(legs, sprint=dict(speed=350))),
                    dict(legs=dict(legs, sprint={})), dict(copy=dict(frames=199, held=0)), dict(copy=dict(frames=200))):
            with self.subTest(gap=gap), self.assertRaises(Missing):
                movement.poses(dict(row, **gap))
        self.assertEqual(len(movement.poses(dict(row, copy=dict(frames=200, held=0.016)))), 1)

    def test_a_blocked_run_cannot_make_ordinary_movement_count_as_a_sprint(self):
        # Both legs hit the scenery. Even the fastest frame was a run.
        legs = {name: dict(speed=350) for name in movement.COURSE}
        legs["run"] = dict(speed=207)
        for speed in (294, 353):
            with self.subTest(speed=speed), self.assertRaises(Missing):
                movement.poses(dict(legs=dict(legs, sprint=dict(speed=speed)), copy=dict(frames=767, held=0.001)))

    def test_landing_must_follow_this_press_and_clear_the_graph_and_controller(self):
        path = [(0, 100), (1, 130), (2, 100), (3, 125), (4, 101)]
        with self.assertRaises(Missing):
            movement.height_path([dict(kind="pos", game="", who="owner", time=2, pos=[0, 1])], "", "owner")
        self.assertTrue(movement.landed(movement.jump_progress(path[:4], 100, 2)))
        row = movement.jump_progress(path, 100, 2)
        self.assertFalse(movement.landed(row))
        with self.assertRaises(Missing):
            movement.landed(row, ON_GROUND)
        self.assertEqual(len(movement.landed(dict(row, character_state=1, in_jump=True), ON_GROUND)), 2)
        self.assertFalse(movement.landed(dict(row, character_state=ON_GROUND, in_jump=False), ON_GROUND))

    def test_missing_graph_placeholder_never_completes_a_jump_or_reissues_space(self):
        ctx, trace = Mock(wait_for=polls(), failure=Failed), Mock()
        trace.entries = [dict(kind="pos", game="client", who="owner", time=i, pos=[0, 0, z])
                         for i, z in enumerate([0, 30, 0])]
        ctx.local_player.return_value = dict(character_state=ON_GROUND)
        ctx.game.return_value.rpc.return_value = dict(ok=True, missing=["bInJumpState"], values=dict(bInJumpState=False))
        with patch.object(locomotion.time, "time", return_value=0), self.assertRaises(Inconclusive):
            locomotion.press_jump(ctx, trace, "guest", 0, 1)
        ctx.hold_key.assert_called_once_with("guest", "space", 0.1)
        self.assertEqual(trace.take.call_count, 3)

    def test_three_delayed_jumps_pass_but_midair_reversals_hops_and_tracking_errors_survive_landing(self):
        owner = [(i / 60, z) for i, z in enumerate([0, 7, 14, 21, 28, 31, 28, 21, 14, 7, 0] * 3)]
        copy = [(t + 0.1, z) for t, z in owner]
        fit = movement.compare_strafe(owner, copy)
        self.assertFalse(movement.jumps(movement.jump_summary(owner, copy, 0, fit)))
        copy[4] = (copy[4][0], 12)
        wrong = movement.jump_summary(owner, copy, 0, dict(fit, worst=36))
        self.assertEqual(len(movement.jumps(wrong)), 3)
        self.assertTrue(movement.jumps(movement.jump_summary(owner, [(t, z / 2) for t, z in owner], 0, fit)))
        overshoot = movement.jump_summary(owner, [(t, z * 1.4) for t, z in owner], 0, fit)
        self.assertIn("copy peak", " ".join(movement.jumps(overshoot)))


class Course(unittest.TestCase):
    def test_gate_tracks_host_strafes_as_well_as_the_guests_complete_course(self):
        ctx = offline()
        with patch.object(copy_poses_every_frame_guest, "movement_course") as course:
            host, guest = Mock(), Mock()
            course.return_value.__enter__.side_effect = [host, guest]
            copy_poses_every_frame_guest.run(ctx)
        self.assertEqual(course.call_args_list, [call(ctx, "host"), call(ctx, "guest")])
        self.assertEqual(host.method_calls, [call.strafe(), call.expect_strafe_in_step()])
        self.assertEqual(guest.method_calls, [call.jump_three_times(), call.expect_smooth_jumps(), call.strafe(),
                                              call.expect_strafe_in_step(), call.walk(), call.run(), call.sprint_back(),
                                              call.curve(), call.expect_pose_moves_every_frame()])

    def test_walk_and_run_follow_the_clear_hall_after_strafing(self):
        ctx = offline()
        course = locomotion.MovementCourse(ctx, Mock(entries=[]), "guest", "host")
        course.walk()
        course.run()
        self.assertEqual(ctx.method_calls, [call.console_on("guest", "player.setangle z 85"),
                                            call.hold_key("guest", "shift+w", 2.5), call.hold_key("guest", "w", 2.5)])

    def sprint_setup(self):
        ctx = offline()
        ctx.player_rests.return_value = (0, 0, 0)
        ctx.game_window.return_value = ({"DISPLAY": ":100"}, "9")
        keys = []

        def send(argv, *, env, **kwargs):
            self.assertEqual(env, {"DISPLAY": ":100"})
            if argv[1] in ("keydown", "keyup"):
                keys.append(tuple(argv[1:]))

        keyboard = patch("coop_harness.actions.input.subprocess.run", side_effect=send)
        return ctx, locomotion.MovementCourse(ctx, Mock(entries=[]), "guest", "host"), keyboard, keys

    def test_sprint_holds_forward_and_sprint_across_frames(self):
        ctx, course, keyboard, keys = self.sprint_setup()
        # A single W takes one step. Dispatching Alt separately stopped Forward.
        ctx.my_position.side_effect = lambda who: (60 if keys == [("keydown", "w")] else 5.84, 0, 0)

        def sprinting(*args):
            self.assertEqual(keys, [("keydown", "w"), ("keydown", "Alt_L")])

        with keyboard, patch.object(locomotion, "wait_frames", side_effect=sprinting) as wait:
            course.sprint_back()
        wait.assert_called_once_with(ctx, "guest", "[guest] sprints for 90 frames", 90, 10)
        self.assertEqual(keys, [("keydown", "w"), ("keydown", "Alt_L"), ("keyup", "Alt_L"), ("keyup", "w")])
        self.assertEqual(ctx.game.return_value.controls.external.call_args_list, [call("keyboard"), call("keyboard")])

    def test_sprint_waits_for_the_run_and_both_keys_come_up_after_a_crash(self):
        ctx, course, keyboard, keys = self.sprint_setup()
        ctx.my_position.side_effect = [(20, 0, 0), (60, 0, 0)]
        with (keyboard, patch.object(locomotion, "wait_frames", side_effect=GameCrash("crash")),
              self.assertRaises(GameCrash)):
            course.sprint_back()
        # Aimed at the host's new spot after its strafe, the guest hits scenery on the way back.
        ctx.console_on.assert_called_once_with("guest", "player.setangle z 265")
        self.assertEqual(ctx.my_position.call_count, 2)
        self.assertEqual(keys, [("keydown", "w"), ("keydown", "Alt_L"), ("keyup", "Alt_L"), ("keyup", "w")])

    def test_leaving_the_course_restores_both_cameras_independently(self):
        ctx = offline()
        ctx.player_copy.return_value = 41
        ctx.player_command.side_effect = [None, OSError("act"), None]
        with patch.object(locomotion, "AnimTrace") as trace, self.assertRaises(GameCrash):
            trace.return_value.__enter__.return_value = Mock(entries=[])
            trace.return_value.__exit__.return_value = False
            with locomotion.movement_course(ctx, "guest"):
                raise GameCrash("crash")
        self.assertEqual(trace.call_args.args[2], {"client": {0x14: "owner"}, "": {41: "copy"}})
        self.assertEqual([c.args for c in ctx.player_command.call_args_list], [
            ("guest", {"cmd": "third_person"}), ("host", {"cmd": "act_cancel"}), ("guest", {"cmd": "first_person"})])
        self.assertEqual([str(error) for error in ctx.cleanup_errors], ["act"])

    def test_each_comparison_starts_at_its_own_leg(self):
        trace = Mock(entries=[dict(time=1), dict(time=5), dict(time=6)])
        course = locomotion.MovementCourse(offline(), trace, "guest", "host")
        course.legs["strafe"] = (5, 6)
        with patch.object(locomotion, "wait_frames"):
            self.assertEqual(course._entries("strafe"), trace.entries[1:])
            self.assertEqual(course._entries(), trace.entries)
        self.assertEqual(trace.take.call_count, 2)


class Furniture(unittest.TestCase):
    def test_the_same_copy_must_reach_the_spit_and_leave_it(self):
        row = dict(copy=41, sit=IN_FURNITURE)
        self.assertFalse(furniture.sits(row, 41, IN_FURNITURE))
        self.assertTrue(furniture.sits(dict(row, sit=0), 41, IN_FURNITURE))
        self.assertTrue(furniture.sits(dict(row, copy=42), 41, IN_FURNITURE))
        self.assertTrue(furniture.sits(dict(copy=42, sit=None), 41, IN_FURNITURE))
        self.assertTrue(furniture.sits(dict(row, copy=None), 41, IN_FURNITURE))
        with self.assertRaises(Missing):
            furniture.sits(dict(row, sit=None), 41, IN_FURNITURE)

    def test_the_spit_is_used_once_and_never_again_while_the_copy_lags(self):
        ctx = offline()
        ctx.player_copy.return_value = ctx.other_player.return_value = 41
        ctx.sit_state.side_effect = [0, IN_FURNITURE, 0, 0, IN_FURNITURE]
        spit = work.CookingSpit(ctx, "guest")
        spit.start_cooking()
        spit.expect_both_cooking()
        ctx.console_on.assert_called_once_with("guest", "player.moveto 00101973")
        self.assertEqual(ctx.sit_state.call_args_list, [call("guest", 0x14)] * 2 + [call("host", 41)] * 3)

    def test_the_guests_log_may_trail_but_not_stay_apart(self):
        host = [1, 1, 2, 2, 2, 3, 3, 3]
        rows = [dict(at=float(i), host=state, guest=host[max(0, i - 1)]) for i, state in enumerate(host)]
        self.assertFalse(furniture.in_step(rows, 5))
        stuck = [dict(row, guest=1) for row in rows]
        self.assertEqual(len(furniture.in_step(stuck, 5)), 1)
        for gap in ([], [dict(rows[0], guest=None)], [rows[0], dict(rows[1], at=6.0)]):
            with self.subTest(gap=gap), self.assertRaises(Missing):
                furniture.in_step(gap, 5)

    def test_only_the_mills_own_moving_parts_are_left_out_of_the_comparison(self):
        ctx = offline()
        ctx.SCENE_KNOWN_WORLD = {("99790 (FLOR 38B0C)", "collision")}
        with work.riverwood_sawmill(ctx):
            self.assertEqual(ctx.SCENE_KNOWN_WORLD, {("99790 (FLOR 38B0C)", "collision"),
                                                     ("71DFC (FURN 71C47)", "collision")})

    def test_an_idle_mill_proves_nothing_and_the_guest_must_reach_the_hosts_new_state(self):
        def mill(*states):
            ctx = offline()
            ctx.world_state.side_effect = [{work.SAWMILL: dict(graph=dict(IsLoaded=state))} for state in states]
            return work.Sawmill(ctx)

        mill(0, 0, 3, 0, 3).expect_log_moves_on_both()
        with self.assertRaisesRegex(Failed, "host.*still 0"):
            mill(0, 0, 0, 0).expect_log_moves_on_both()
        with self.assertRaisesRegex(Failed, "guest.*follows"):
            mill(0, 3, 0, 0, 0).expect_log_moves_on_both()
        with self.assertRaises(Inconclusive):
            mill(None, None, None).expect_log_moves_on_both()


class Town(unittest.TestCase):
    def gate_visit(self, guest):
        ctx = offline()
        ctx.my_position.side_effect = ctx.player_rests.side_effect = lambda who: [100 if who == "host" else 200, 0, 5]
        closed = dict(open_state=3, has_3d=True, hidden=False)
        ctx.world_state.side_effect = lambda who, ids=None: {0x1A704: closed} if who == "host" else guest
        return ctx

    def test_both_players_see_the_gate_close_before_returning_to_the_market(self):
        ctx = self.gate_visit({})
        closed = {0x1A704: dict(open_state=3, has_3d=True, hidden=False)}
        opening = {0x1A704: dict(closed[0x1A704], open_state=2)}
        ctx.world_state.side_effect = [opening, closed, opening, closed, closed, closed]
        town.Market(ctx).watch_city_doors_close()
        self.assertEqual([c.args[:2] for c in ctx.place_before.call_args_list], [("host", 0x1A704), ("guest", 0x1A704)])
        self.assertEqual(ctx.world_state.call_count, 6)
        self.assertEqual(ctx.player_command.call_args_list, [call("host", dict(cmd="place", position=[100, 0, 5])),
                                                             call("guest", dict(cmd="place", position=[200, 0, 5]))])
        ctx.object_command.assert_not_called()

    def test_unseen_moving_or_different_gates_cannot_pass(self):
        for change in (dict(open_state=2), dict(hidden=True), dict(has_3d=False), dict(lock={"locked": True}),
                       dict(collision=[{"node": "FrontGateDoor11"}])):
            guest = dict(open_state=3, has_3d=True, hidden=False) | change
            ctx = self.gate_visit({0x1A704: guest})
            with self.subTest(change=change):
                with self.assertRaises(Failed) as failure:
                    town.Market(ctx).watch_city_doors_close()
                self.assertNotIsInstance(failure.exception, Inconclusive)
                self.assertEqual(ctx.player_command.call_count, 2)
        with self.assertRaises(Inconclusive):
            town.Market(self.gate_visit({})).watch_city_doors_close()

    def test_two_identical_stuck_gates_fail_too(self):
        ctx = self.gate_visit({})
        ctx.world_state.side_effect = None
        ctx.world_state.return_value = {0x1A704: dict(open_state=2, has_3d=True, hidden=False)}
        with self.assertRaisesRegex(Failed, "open_state"):
            town.Market(ctx).watch_city_doors_close()

    def test_players_also_see_each_moving_load_door_once_and_leave_its_lock_alone(self):
        for stuck in (False, True):
            ctx = self.gate_visit({})
            closed = dict(type=29, open_state=3, has_3d=True, hidden=False, rotation=[0, 0, math.pi])
            moving = dict(closed, open_state=2)
            ctx.game.return_value.rpc.side_effect = lambda req: dict(ok=True, linked=7 if req["object"] == 8 else 0)

            def read(who, ids=None):
                if ids:
                    return {i: moving if stuck and i == 8 else closed for i in ids}
                return {0x1A704: closed, 7: closed, 8: moving, 9: moving}

            ctx.world_state.side_effect = read
            with self.subTest(stuck=stuck):
                if stuck:
                    with self.assertRaisesRegex(Failed, "open_state"):
                        town.Market(ctx).watch_city_doors_close()
                else:
                    town.Market(ctx).watch_city_doors_close()
                self.assertEqual([c.args[1] for c in ctx.place_before.call_args_list], [0x1A704, 0x1A704, 8, 8])
                ctx.object_command.assert_not_called()

    def test_return_to_market_after_crash_attempts_both_players_independently(self):
        ctx = self.gate_visit({})
        ctx.place_before.side_effect = [None, GameCrash("lost guest")]
        ctx.player_command.side_effect = [OSError("host"), None]
        with self.assertRaises(GameCrash):
            town.Market(ctx).watch_city_doors_close()
        self.assertEqual(ctx.player_command.call_count, 2)
        self.assertIsInstance(ctx.cleanup_errors[0], OSError)

    def test_missing_the_return_to_market_invalidates_the_comparison(self):
        ctx = self.gate_visit({0x1A704: dict(open_state=3, has_3d=True, hidden=False)})
        ctx.player_rests.side_effect = lambda who: [26953, 341, -1753]
        with self.assertRaises(Inconclusive):
            town.Market(ctx).watch_city_doors_close()

    def test_aela_must_be_away_on_the_host_before_the_guest_alone_moves_her(self):
        ctx = offline()
        ctx.actor_place.side_effect = [dict(has_3d=False), dict(has_3d=False, position=town.BESIDE_GUEST)]
        town.Market(ctx).aela_walks_up_on_guest_alone()
        ctx.player_command.assert_called_once_with("guest", dict(cmd="move_actor", actor=town.AELA,
                                                                 position=town.BESIDE_GUEST))
        for place in (dict(has_3d=True), {}):
            ctx = offline()
            ctx.actor_place.side_effect = [place]
            with self.subTest(place=place), self.assertRaises(Inconclusive):
                town.Market(ctx).aela_walks_up_on_guest_alone()
            ctx.player_command.assert_not_called()

    def test_a_guest_that_never_moved_aela_proves_nothing(self):
        ctx = offline()
        ctx.actor_place.side_effect = [dict(has_3d=False), dict(has_3d=False, position=[0, 0, 0])]
        with self.assertRaisesRegex(Inconclusive, "Aela stands beside"):
            town.Market(ctx).aela_walks_up_on_guest_alone()

    def test_the_dog_and_ten_copies_need_nearly_every_update(self):
        ctx = offline()
        ctx.resolve.return_value = 7
        watched = dict(by_owner={7: 480}, owner_updates={7: 500}, copies={},
                       coverage={str(i): [480, 500] for i in range(10)})
        ctx.graph_stream_check.return_value = watched
        market = town.Market(ctx)
        market.expect_copies_follow_graphs()
        for wrong in (dict(by_owner={7: 440}), dict(coverage={"1": [480, 500]})):
            ctx.graph_stream_check.return_value = dict(watched, **wrong)
            with self.subTest(wrong=wrong), self.assertRaises(Failed):
                market.expect_copies_follow_graphs()

    def test_the_clock_runs_again_and_the_scene_is_cleared_after_a_failure(self):
        ctx = offline()
        with self.assertRaises(GameCrash), town.whiterun_market(ctx) as market, market.clock_stopped():
            raise GameCrash("crash")
        ctx.unpin_world.assert_called_once_with()
        ctx.unstage.assert_called_once_with()


class ClipLoads(unittest.TestCase):
    def test_released_loads_have_to_finish_for_the_deleted_copy(self):
        turn = dict(live=True, kind=47, copy=41, reader=7, owner_gone=False, callback_held=True)
        for queue, passes in (([[turn], [dict(turn, copy=42)]], True), ([[turn]] * 3, False),
                              ([[dict(turn, callback_held=False)]] * 3, False)):
            ctx = offline()
            ctx.copy_goes_while_turn_loads.return_value = 41
            ctx.queued_clip_loads.side_effect = queue
            with (self.subTest(passes=passes), patch.object(clip_loads, "wait_frames") as frames,
                  clip_loads.guest_clips_held(ctx) as clips):
                clips.npc_goes_as_its_copy_turns()
                if passes:
                    clips.expect_loads_finish()
                    frames.assert_called_once()
                else:
                    with self.assertRaisesRegex(Failed, "still queued"):
                        clips.expect_loads_finish()
            ctx.copy_goes_while_turn_loads.assert_called_once_with(LYDIA)
            self.assertEqual(ctx.hold_clip_loads.call_args_list, [call("client"), call("client", False)])
            ctx.unstage.assert_called_once_with()

    def test_an_unanswered_hold_still_clears_the_stage(self):
        ctx = offline()
        ctx.hold_clip_loads.side_effect = TestFailure("no answer")
        with self.assertRaisesRegex(TestFailure, "no answer"), clip_loads.guest_clips_held(ctx, at="Riverwood"):
            pass
        ctx.scene.assert_called_once_with(at="coc Riverwood")
        ctx.unstage.assert_called_once_with()
