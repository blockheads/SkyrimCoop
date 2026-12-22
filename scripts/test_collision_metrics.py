"""A physics object's motion as numbers: a flight reads clean, a teleport and a shake show."""
import math
import types
import unittest

from coop_harness import collision_metrics as metrics


def flight(speed=120.0, frames=60, dt=1 / 60):
    """Slides along x at `speed`, then rests."""
    path = [(i * dt, [i * dt * speed, 0.0, 0.0], speed) for i in range(frames)]
    end = path[-1][1]
    return path + [((frames + i) * dt, end, 0.0) for i in range(10)]


class Measure(unittest.TestCase):
    def test_a_flight_has_no_jump(self):
        m = metrics.measure(flight())
        self.assertAlmostEqual(m["moved"], 118.0, delta=0.5)
        self.assertLess(m["jump"], 0.01)
        self.assertEqual(m["turns"], 0)
        self.assertAlmostEqual(m["peak"], 120.0)

    def test_two_havok_steps_in_one_frame_are_no_jump(self):
        path = flight()
        path[10] = (path[10][0], path[11][1], path[10][2])  # a frame with two steps
        self.assertLess(metrics.measure(path)["jump"], 0.01)

    def test_a_rest_placed_elsewhere_is_a_jump(self):
        path = flight()
        last = path[-1]
        path.append((last[0] + 1 / 60, [last[1][0] + 13.6, 0.0, 0.0], 0.0))
        self.assertAlmostEqual(metrics.measure(path)["jump"], 13.6, delta=0.1)

    def test_a_tiny_correction_after_rest_does_not_extend_the_flight(self):
        path = flight()
        original = metrics.measure(path)
        path.extend((i / 60, [118., 0., 0.], 0.) for i in range(70, 115))
        path.append((115 / 60, [118.112, 0., 0.], 0.))
        corrected = metrics.measure(path)
        self.assertEqual(corrected["seconds"], original["seconds"])
        self.assertAlmostEqual(corrected["path"], original["path"] + .112)
        self.assertAlmostEqual(corrected["jump"], .112)
        self.assertEqual(corrected["rest"], [118.112, 0., 0.])

    def test_rocking_within_half_a_unit_after_rest_is_rest(self):
        path = flight()
        original = metrics.measure(path)
        path.extend((i / 60, [118., 0., 0.], 0.) for i in range(70, 115))
        path.extend(((115 + i) / 60, [118. + (.1 if i % 2 == 0 else 0.), 0., 0.], 0.) for i in range(8))
        measured = metrics.measure(path)
        self.assertEqual(measured["turns"], 7)
        self.assertAlmostEqual(measured["seconds"], original["seconds"])

    def test_a_walk_back_beyond_half_a_unit_counts_even_if_each_step_is_small(self):
        path = flight()
        path.extend((i / 60, [118., 0., 0.], 0.) for i in range(70, 115))
        path.extend(((115 + i) / 60, [118. + .1 * (i + 1), 0., 0.], 0.) for i in range(8))
        self.assertAlmostEqual(metrics.measure(path)["seconds"], 121 / 60)

    def test_jitter_through_a_long_pause_then_a_sub_unit_step_is_rest(self):
        # drop_on_pile 20261221-011344, the guest's bucket: still from 4.95 s, 4.5 s of steps under MOVE adding up to
        # 0.7 units (net 0.06), then one 0.142 step at 9.46 s. Its rest began at 4.95 s.
        path = flight()
        original = metrics.measure(path)
        end = path[-1][0]
        path.extend((end + i / 60, [118. + (.004 if i % 2 else 0.), 0., 0.], 0.) for i in range(1, 270))
        path.append((end + 271 / 60, [118.142, 0., 0.], 0.))
        self.assertAlmostEqual(metrics.measure(path)["seconds"], original["seconds"])

    def test_a_small_last_step_after_a_short_pause_or_missing_frames_still_counts(self):
        for t in (70 / 60, 3.0):
            path = flight() + [(t, [118.112, 0., 0.], 0.)]
            self.assertAlmostEqual(metrics.measure(path)["seconds"], t - 1 / 60)

    def test_back_and_forth_counts_turns(self):
        path = [(i / 60, [(i % 2) * 2.0, 0.0, 0.0], 120.0) for i in range(10)]
        self.assertEqual(metrics.measure(path)["turns"], 8)

    def test_small_contact_steps_are_recorded_and_a_short_visible_shake_fails(self):
        limit = dict(jump=15.0, turns=18.75)

        def rocking(distance, frames):
            return metrics.measure([(i / 60, [(i % 2) * distance, 0., 0.], 60 * distance) for i in range(frames)])

        small = rocking(.355, 36)
        self.assertEqual(small["turns"], 34)
        self.assertFalse(metrics.compare([small], {}, limit))
        self.assertFalse(metrics.compare([rocking(1., 8)], {}, limit))
        shake = rocking(1., 9)
        self.assertIn("7 visible turns in one second", " ".join(metrics.compare([small, shake, small], {}, limit)))
        group = metrics.measure_group([small, shake])
        self.assertIn("7 visible turns in one second", " ".join(metrics.compare([group], {}, limit)))

    def test_the_total_visible_turn_limit_still_catches_slow_repeated_rocking(self):
        path = [(i / 3, [(i % 2) * 2., 0., 0.], 6.) for i in range(22)]
        result = metrics.compare([metrics.measure(path)], {}, dict(jump=15.0, turns=18.75))
        self.assertIn("turns 20.0", " ".join(result))


    def test_a_keyframed_body_moving_evenly_with_no_speed_read_has_no_jump(self):
        path = [(t, p, 0.0) for t, p, _ in flight()]
        m = metrics.measure(path)
        self.assertLess(m["jump"], 0.01)
        self.assertAlmostEqual(m["peak"], 120.0, delta=1.0)

    def test_a_snap_among_even_steps_is_still_a_jump(self):
        path = [(t, p, 0.0) for t, p, _ in flight()]
        path = path[:30] + [(t, [p[0] + 12.0, p[1], p[2]], s) for t, p, s in path[30:]]
        self.assertGreater(metrics.measure(path)["jump"], 7.0)


class Group(unittest.TestCase):
    def test_a_pile_reads_as_one_and_keeps_its_worst_jump(self):
        snapped = flight(110.0)
        snapped.append((snapped[-1][0] + 1 / 60, [snapped[-1][1][0] + 10.0, 0.0, 0.0], 0.0))
        still = [(i / 60, [0.0, 0.0, 0.0], 0.0) for i in range(10)]
        group = metrics.measure_group([metrics.measure(flight()), metrics.measure(snapped), metrics.measure(still), None])
        self.assertEqual(group["moved"], 2)
        self.assertAlmostEqual(group["jump"], 10.0, delta=0.1)


class Envelope(unittest.TestCase):
    def test_a_run_inside_vanillas_range_passes_and_a_snap_fails(self):
        runs = [metrics.measure(flight(speed)) for speed in (100.0, 120.0, 140.0)]
        ranges = metrics.envelope(runs)
        self.assertEqual(metrics.outside(metrics.measure(flight(110.0)), ranges), [])
        snapped = flight(110.0)
        snapped.append((snapped[-1][0] + 1 / 60, [snapped[-1][1][0] + 10.0, 0.0, 0.0], 0.0))
        self.assertTrue(any(line.startswith("jump") for line in metrics.outside(metrics.measure(snapped), ranges)))


    def test_speed_and_time_to_rest_take_a_quarter_of_the_bound_and_the_rest_a_tenth(self):
        runs = [dict(peak=400.0, seconds=4.0, moved=100.0), dict(peak=420.0, seconds=4.2, moved=104.0)]
        ranges = metrics.envelope(runs)
        self.assertEqual(ranges["peak"], [300.0, 525.0])
        self.assertEqual([round(x, 2) for x in ranges["seconds"]], [3.0, 5.25])
        self.assertEqual([round(x, 1) for x in ranges["moved"]], [90.0, 114.4])

    def test_the_saved_ranges_are_the_envelope_of_the_saved_rounds(self):
        import json
        from coop_harness.actions.collisions import BASELINE
        for kind, trial in json.loads(BASELINE.read_text()).items():
            rounds = [run for sample in trial["runs"].values() for run in sample]
            self.assertEqual(trial["rounds"], len(rounds), kind)
            for key, ranges in trial["ranges"].items():
                self.assertEqual(ranges, metrics.envelope([run[key] for run in rounds]), f"{kind} {key}")


class AgainstOwner(unittest.TestCase):
    def test_a_copy_within_a_quarter_of_its_owner_over_ten_frames_passes(self):
        owners = [dict(moved=40.0, peak10=128.0)]
        self.assertEqual(metrics.against_owner([dict(moved=40.0, peak10=97.0)], owners), [])
        self.assertEqual(metrics.against_owner([dict(moved=40.0, peak10=95.1)], owners),
                         ["peak over ten frames 95.1 in round 1 (its owner's game 128.0, 32.0 either way)"])

    def test_a_round_its_owner_did_not_move_in_is_not_judged(self):
        # push_mixed 20261221-000346: the owner's object went nowhere (a 0.3 s blip), its copy stayed still.
        self.assertEqual(metrics.against_owner([dict(moved=0.0, peak10=0.1)], [dict(moved=0.0, peak10=49.8)]), [])
        self.assertEqual(metrics.against_owner([dict(moved=0, peak10=0.1)], [dict(moved=0, peak10=49.8)], group=True), [])
        self.assertTrue(metrics.against_owner([dict(moved=1, peak10=0.1)], [dict(moved=1, peak10=49.8)], group=True))

    def test_ten_frames_reads_a_steady_speed_as_five_do(self):
        m = metrics.measure(flight())
        self.assertAlmostEqual(m["peak10"], m["peak"])

class KeptPaths(unittest.TestCase):
    def test_a_kept_round_scores_as_the_trial_measured_it(self):
        from coop_harness.actions.collisions import TRIALS, baseline_runs, compact_path, round_metrics
        trial = TRIALS["push_mixed"]
        paths = [flight(speed=60.0 + 10 * n) for n in range(len(trial["items"]))]
        measured, _ = round_metrics(trial, paths)
        kept = baseline_runs("push_mixed", [{"paths": [compact_path(p) for p in paths], "held_z": None}])[0]
        for key, m in measured.items():
            for metric in ("moved", "seconds", "peak", "path"):
                self.assertAlmostEqual(kept[key][metric], m[metric], delta=0.01, msg=f"{key} {metric}")

    def test_the_saved_baseline_is_what_its_kept_paths_score(self):
        import copy, json
        from coop_harness.actions.collisions import BASELINE, baseline_from_paths, baseline_paths
        if not baseline_paths().exists():
            self.skipTest("no kept baseline paths yet")
        saved = json.loads(BASELINE.read_text())
        self.assertEqual(baseline_from_paths(copy.deepcopy(saved)), saved)


class LevelStaging(unittest.TestCase):
    """A carried object is staged again until it rests level on the walker's game: a tilt of a few tenths of a degree
    moves the grab's pivot and the hold hangs about 10 units higher (20261221, carry_into_pile)."""

    @staticmethod
    def about_y(degrees):
        half = math.radians(degrees) / 2
        return [0.0, math.sin(half), 0.0, math.cos(half)]

    def test_tilt_is_the_angle_from_upright_whatever_the_heading(self):
        self.assertAlmostEqual(metrics.tilt_degrees([0.0, 0.0, 0.0, 1.0]), 0.0)
        self.assertAlmostEqual(metrics.tilt_degrees(self.about_y(-0.3)), 0.3, places=4)
        turned = [0.0, 0.0, math.sin(math.radians(45)), math.cos(math.radians(45))]
        self.assertAlmostEqual(metrics.tilt_degrees(turned), 0.0, places=4)

    def staging(self, tilts):
        from coop_harness.actions.collisions import stage_level
        staged = []
        tilt = iter(tilts)
        ctx = types.SimpleNamespace(stage_objects=lambda *a, **kw: staged.append((a, kw)),
                                    body_of=lambda game, ref: {"rotation": self.about_y(next(tilt)), "game": game})
        return ctx, staged, stage_level

    def test_a_tilted_rest_relevels_only_the_carried_object_until_level(self):
        from coop_harness.actions.collisions import RELEVEL_LIFT
        ctx, staged, stage_level = self.staging([-0.3, -0.25, 0.04])
        objects = [{"": i, "client": i + 100} for i in range(1, 14)]
        stage_level(ctx, "carry_into_pile", objects, ["", "client"], "client")
        self.assertEqual(len(staged), 3)
        self.assertEqual(staged[0][1], {})
        for _, kwargs in staged[1:]:
            self.assertEqual(kwargs, {"only": (0,), "lift": RELEVEL_LIFT})

    def test_a_tipped_carried_object_past_relevel_limit_stages_all_objects_again(self):
        ctx, staged, stage_level = self.staging([-12.0, 0.04])
        objects = [{"": 1, "client": 101}, {"": 2, "client": 102}]
        stage_level(ctx, "carry_into_pile", objects, ["", "client"], "client")
        self.assertEqual(len(staged), 2)
        self.assertEqual(staged[0][1], {})
        self.assertEqual(staged[1][1], {})

    def test_still_tilted_after_every_try_is_inconclusive_naming_the_tilt(self):
        from coop_harness.actions.collisions import LEVEL_TRIES, RELEVEL_LIFT
        from coop_harness.errors import Inconclusive
        ctx, staged, stage_level = self.staging([-0.3] * LEVEL_TRIES)
        with self.assertRaisesRegex(Inconclusive, r"tilted 0\.30 degrees"):
            stage_level(ctx, "carry_into_pile", [{"": 1}], [""], "")
        self.assertEqual(len(staged), LEVEL_TRIES)
        self.assertEqual(staged[0][1], {})
        for _, kwargs in staged[1:]:
            self.assertEqual(kwargs, {"only": (0,), "lift": RELEVEL_LIFT})

    def test_a_trial_without_a_carry_stages_once(self):
        ctx, staged, stage_level = self.staging([])
        stage_level(ctx, "drop_on_bottles", [{"": 1}], [""], "")
        self.assertEqual(len(staged), 1)

    def stack_staging(self, attempts):
        from coop_harness.actions.collisions import stage_level
        staged = []
        current = [None]

        def stage(*args):
            staged.append(args)
            current[0] = next(rows)

        rows = iter(attempts)
        ctx = types.SimpleNamespace(stage_objects=stage, body_of=lambda _game, ref: current[0][ref])
        return ctx, staged, stage_level

    def test_a_fallen_stacked_wheel_is_staged_again_until_it_rests_on_the_stack(self):
        upright = [0.0, 0.0, 0.0, 1.0]
        upside_down = [-0.315, -0.949, 0.013, -0.003]
        base = {"position": [-263.0, 2035.0, 6976.35], "rotation": upright}
        attempts = [
            {1: base, 2: {"position": [-310.2, 2037.9, 6992.5], "rotation": upside_down}},  # 072731: 47 u off, flipped
            {1: base, 2: {"position": [-263.0, 2035.0, 6976.4], "rotation": upright}},      # on floor, not stacked
            {1: base, 2: {"position": [-262.8, 2035.1, 6992.1], "rotation": upright}},      # stacked upright
        ]
        ctx, staged, stage_level = self.stack_staging(attempts)
        stage_level(ctx, "stack_release", [{"": 1}, {"": 2}], [""], "")
        self.assertEqual(len(staged), 3)

    def test_still_off_its_stack_after_every_try_is_inconclusive_naming_where_it_lay(self):
        from coop_harness.actions.collisions import LEVEL_TRIES
        from coop_harness.errors import Inconclusive
        base = {"position": [-269.3, 2035.6, 6976.35], "rotation": [0.0, 0.0, 0.0, 1.0]}
        fallen = {"position": [-310.2, 2037.9, 6992.5], "rotation": [-0.315, -0.949, 0.013, -0.003]}
        ctx, staged, stage_level = self.stack_staging([{1: base, 2: fallen}] * LEVEL_TRIES)
        with self.assertRaisesRegex(Inconclusive, r"-310\.2.*2037\.9.*6992\.5"):
            stage_level(ctx, "stack_release", [{"": 1}, {"": 2}], [""], "")
        self.assertEqual(len(staged), LEVEL_TRIES)


class KeptPoses(unittest.TestCase):
    def test_a_kept_pose_is_each_frames_rotation_and_spin(self):
        from coop_harness.actions.collisions import compact_pose
        entries = [{"id": 7, "t": 1_000_000, "position_3d": [0, 0, 0],
                    "bodies": [{"rotation": [0.0, 0.1, 0.0, 0.995], "spin": [0.0, 2.5, 0.0]}]},
                   {"id": 8, "t": 1_000_000, "position_3d": [0, 0, 0], "bodies": [{}]},
                   {"id": 7, "t": 1_016_000, "position_3d": [0, 0, 0], "bodies": [{}]}]
        self.assertEqual(compact_pose(metrics.pose_path(entries, 7)),
                         [[1.0, 0.0, 0.1, 0.0, 0.995, 0.0, 2.5, 0.0], [1.016, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0]])


class Limits(unittest.TestCase):
    def test_a_jump_nobody_sees_passes_and_one_past_it_fails(self):
        ranges = {"0": dict(jump=[0.0, 1.0], turns=[0.0, 2])}
        limit = metrics.limits(ranges)
        self.assertEqual(limit, dict(jump=metrics.VISIBLE_JUMP, turns=2))
        quiet = dict(jump=13.6, turns=2)
        self.assertEqual(metrics.compare([quiet], {}, limit), [])
        self.assertEqual(metrics.compare([quiet, dict(jump=23.5, turns=0)], {}, limit), ["jump 23.5 (up to 15.0 allowed)"])

    def test_turns_and_jump_take_the_most_vanilla_shows_in_any_trial(self):
        ranges = {"0": dict(jump=[0.0, 1.0], turns=[0.0, 6])}
        other = {"pile": {"ranges": {"all": dict(jump=[0.0, 21.0], turns=[0.0, 18.75])}}, "line": {"ranges": ranges}}
        limit = metrics.limits(ranges, other)
        self.assertEqual(limit, dict(jump=21.0, turns=18.75))
        self.assertEqual(metrics.compare([dict(jump=0.0, turns=9)], {}, limit), [])
        self.assertEqual(metrics.compare([dict(jump=0.0, turns=233)], {}, limit), ["turns 233.0 (up to 18.8 allowed)"])


class Rounds(unittest.TestCase):
    def setUp(self):
        self.ranges = {"0": metrics.envelope([metrics.measure(flight(speed)) for speed in (100.0, 120.0, 140.0)])}
        self.limit = metrics.limits(self.ranges)

    def test_one_odd_round_of_three_is_havok(self):
        rounds = [metrics.measure(flight(s)) for s in (110.0, 400.0, 120.0)]
        self.assertEqual(metrics.compare(rounds, self.ranges["0"], self.limit), [])

    def test_a_habit_fails(self):
        rounds = [metrics.measure(flight(s)) for s in (400.0, 410.0, 120.0)]
        self.assertTrue(any(line.startswith("peak") for line in metrics.compare(rounds, self.ranges["0"], self.limit)))

    def test_one_snap_in_any_round_fails(self):
        snapped = flight(110.0)
        snapped.append((snapped[-1][0] + 1 / 60, [snapped[-1][1][0] + 20.0, 0.0, 0.0], 0.0))
        rounds = [metrics.measure(flight()), metrics.measure(snapped), metrics.measure(flight())]
        self.assertTrue(any(line.startswith("jump") for line in metrics.compare(rounds, self.ranges["0"], self.limit)))



class SleptMoving(unittest.TestCase):
    @staticmethod
    def frames(*states):
        return [{"id": 7, "bodies": [{"awake": awake, "velocity": [speed, 0.0, 0.0]}]} for awake, speed in states]

    def test_a_falling_wheel_put_to_sleep_counts(self):
        self.assertEqual(metrics.slept_moving(self.frames((True, 0.0), (True, 90.0), (False, 0.0)), 7), 1)

    def test_havok_sleeping_a_still_body_does_not(self):
        self.assertEqual(metrics.slept_moving(self.frames((True, 40.0), (True, 1.0), (False, 0.0)), 7), 0)

    def test_havok_counting_a_rocking_body_still_does_not(self):
        # pile_carry_release 20261221-050206: a let go wheel rocking at 21 units/s slept on counts 1, 6.
        frames = self.frames((True, 0.0), (True, 21.0), (False, 0.0))
        frames[2]["bodies"][0]["sleep"] = {"counts": [1, 6], "fastest": [0.54, 0.64]}
        self.assertEqual(metrics.slept_moving(frames, 7), 0)

    def test_a_body_that_landed_in_the_sleeps_frame_does_not(self):
        # guest-push-mixed 20261221-221334 drop_on_pile: a neighbour's placed rest woke a bucket, it dropped 0.33 units
        # (22 units/s a frame) and bounced; its island slept a frame later with it at 0.81.
        self.assertEqual(metrics.slept_moving(self.frames((True, 11.0), (True, 22.2), (False, 0.81)), 7), 0)
        self.assertEqual(metrics.slept_moving(self.frames((True, 11.0), (True, 22.2), (False, 5.35)), 7), 1)

    def test_a_deactivate_counts_whatever_the_counts(self):
        frames = self.frames((True, 0.0), (True, 21.0), (False, 0.0))
        frames[2]["bodies"][0]["sleep"] = {"counts": [0, 6], "fastest": [3.4e38, 3.4e38]}
        self.assertEqual(metrics.slept_moving(frames, 7), 1)


class ObjectName(unittest.TestCase):
    def test_every_key_a_trial_reports_has_words(self):
        objects = ["64B33 FF000805", "64B33 FF000813"]
        self.assertEqual(metrics.object_name("released", objects), "the let go object")
        self.assertEqual(metrics.object_name("1", objects), "object 1 (64B33 FF000813)")
        self.assertEqual(metrics.object_name("later", objects), "later")


if __name__ == "__main__":
    unittest.main()
