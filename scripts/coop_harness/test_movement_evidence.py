"""Replay steering, poses, jump traces and detection from the player and copy."""
import math
import unittest
from unittest.mock import Mock, patch

from .checks import Missing, movement
from .common import ON_GROUND
from .errors import Inconclusive, TestFailure
from .scenarios import movement as story
from .test_live_oracles import wait


class MovementEvidence(unittest.TestCase):
    def test_only_a_nearby_high_process_copy_facing_the_sneaker_is_a_control(self):
        row = dict(high=True, player=[0, 300, 1], copy=[0, 0, 2], rotation=[0, 0, math.tau])
        self.assertFalse(movement.watching(row))
        wrong = dict(row, high=False, player=[0, 400, 0], rotation=[0, 0, 0.5])
        self.assertEqual(len(movement.watching(wrong)), 3)
        with self.assertRaises(Missing):
            movement.watching(dict(row, rotation=[0, 0, math.nan]))

    def test_eye_and_other_player_source_are_independent(self):
        eye = dict(level=-1, sources=[dict(other_player=True, not_on_meter=True)])
        self.assertFalse(movement.hidden_eye(eye, watching=True))
        eye["level"] = 0
        eye["sources"][0]["not_on_meter"] = False
        self.assertEqual(len(movement.hidden_eye(eye, watching=True)), 2)
        with self.assertRaises(Missing):
            movement.hidden_eye(dict(level=-1), watching=True)

    def test_sightline_uses_one_status_and_does_not_retry_the_turn_or_mix_knowledge_across_polls(self):
        ctx = Mock(wait_for=wait, failure=TestFailure, cleanup_errors=[])
        ctx.other_player.side_effect = [51, 52]
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, high=False, not_on_meter=True), dict(ok=True, high=True)]
        ctx.game.return_value.read_status.return_value = dict(player=dict(position=[0, 10, 0]),
            actors={"51": dict(actual=[0, 0, 0], rotation=[0, 0, 0])})
        with self.assertRaises(Inconclusive):
            story.watched_sneaker(ctx, "client", "")
        ctx.face.assert_called_once_with("", 52)
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        ctx.sneak.assert_called_with("client", False)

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
        self.assertEqual(len(movement.strafe(dict(late, stutters=1, examples=[[1, 300, 600]]))), 2)
        for gap in (dict(lags=[]), dict(lags=[16], judged=29), dict(tracking=None)):
            with self.assertRaises(Missing):
                movement.strafe(dict(late, **gap))

    def test_an_empty_alignment_cannot_beat_a_real_nonzero_error(self):
        fit = movement.compare_strafe([(0, 0), (0.02, 2)], [(0.01, 3)])
        self.assertEqual(fit["worst"], 2)
        self.assertIsNone(movement.compare_strafe([(0, 0), (1, 1)], [(2, 2)]))

    def test_pose_hold_threshold_requires_all_four_drives_and_enough_drawn_frames(self):
        row = {name: dict(frames=50) for name in movement.COURSE}
        row["pose"] = dict(copy=dict(frames=200, held=0.015))
        self.assertFalse(movement.poses(row))
        with self.assertRaises(Missing):
            movement.poses(dict(row, curve=None))
        row["pose"]["copy"]["frames"] -= 1
        with self.assertRaises(Missing):
            movement.poses(row)
        row["pose"]["copy"].update(frames=200, held=0.016)
        self.assertTrue(movement.poses(row))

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
        ctx, trace = Mock(wait_for=wait, failure=TestFailure), Mock()
        trace.entries = [dict(kind="pos", game="client", who="owner", time=i, pos=[0, 0, z])
                         for i, z in enumerate([0, 30, 0])]
        ctx.local_player.return_value = dict(character_state=ON_GROUND)
        ctx.game.return_value.rpc.return_value = dict(ok=True, missing=["bInJumpState"], values=dict(bInJumpState=False))
        with patch.object(story.time, "time", return_value=0), self.assertRaises(Inconclusive):
            story.press_jump(ctx, trace, "client", "", 0, 1)
        ctx.hold_key.assert_called_once_with("client", "space", 0.1)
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
