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
        self.assertEqual(m["shake"], 0)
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
        self.assertAlmostEqual(metrics.measure(path)["seconds"], original["seconds"])

    def test_a_walk_back_beyond_half_a_unit_counts_even_if_each_step_is_small(self):
        path = flight()
        path.extend((i / 60, [118., 0., 0.], 0.) for i in range(70, 115))
        path.extend(((115 + i) / 60, [118. + .1 * (i + 1), 0., 0.], 0.) for i in range(8))
        self.assertAlmostEqual(metrics.measure(path)["seconds"], 121 / 60)

    def test_jitter_through_a_long_pause_then_a_sub_unit_step_is_rest(self):
        # drop_on_pile, the guest's bucket: still from 4.95 s, 4.5 s of steps under MOVE adding up to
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

    def test_a_body_that_turns_back_all_through_a_second_shakes(self):
        def rocking(distance, frames):
            return metrics.measure([(i / 60, [(i % 2) * distance, 0., 0.], 60 * distance) for i in range(frames)])

        self.assertEqual(rocking(.355, 36)["shake"], 0)  # contact with the floor, too small to see
        for frames, fails in ((14, False), (15, True)):
            shake = rocking(1., frames)
            for m in (shake, metrics.measure_group([rocking(.355, 36), shake])):
                self.assertEqual(any(line.startswith("shake") for line in metrics.compare([m], {"shake": [0, metrics.MAX_SHAKE]})), fails)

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
        self.assertAlmostEqual(group["path"], 118.0 + 118.0 * 110 / 120 + 10.0, delta=0.1)
        self.assertAlmostEqual(group["jump"], 10.0, delta=0.1)


class Envelope(unittest.TestCase):
    def setUp(self):
        self.ranges = metrics.envelope([metrics.measure(flight(speed)) for speed in (100.0, 120.0, 140.0)])

    def test_an_object_may_go_half_as_far_again_and_at_least_a_little(self):
        ranges = metrics.envelope([dict(peak=400.0, seconds=1.0, moved=10.0), dict(peak=420.0, seconds=1.2, moved=14.0)])
        self.assertEqual(ranges["peak"], [200.0, 630.0])
        self.assertEqual(ranges["seconds"], [0.0, 2.2])
        self.assertEqual(ranges["moved"], [0.0, 34.0])

    def test_every_trial_has_vanilla_rounds_with_its_own_objects(self):
        import json
        from coop_harness.actions.collisions import BASELINE, TRIALS, vanilla_ranges
        baseline = json.loads(BASELINE.read_text())
        self.assertEqual(set(baseline), set(TRIALS))
        for kind, trial in TRIALS.items():
            self.assertEqual(baseline[kind]["items"], [base for base, *_ in trial["items"]], kind)
            keys = {"all"} if trial.get("group") else {str(n) for n in range(len(trial["items"]))}
            keys |= {"carried"} if trial.get("carry") else {"released"} if "grab" in trial else set()
            ranges = vanilla_ranges(kind)
            self.assertEqual(set(ranges), keys, kind)
            for key, bounds in ranges.items():
                needs = {"jump", "shake", "path", "seconds", "peak"} | ({"moved"} if key != "all" else set())
                self.assertEqual(set(bounds), needs | ({"fell"} if key == "released" else set()), f"{kind} {key}")

    def test_the_middle_round_is_judged(self):
        snapped = flight(110.0)
        snapped.append((snapped[-1][0] + 1 / 60, [snapped[-1][1][0] + 40.0, 0.0, 0.0], 0.0))
        good, fast, snap = metrics.measure(flight(110.0)), metrics.measure(flight(400.0)), metrics.measure(snapped)
        for rounds, wrong in (([good, fast, good], None), ([fast, fast, good], "peak"),
                              ([good, snap, good], None), ([snap, good, snap], "jump")):
            found = metrics.compare(rounds, self.ranges)
            self.assertEqual(any(line.startswith(wrong) for line in found) if wrong else bool(found), bool(wrong), found)


class LevelStaging(unittest.TestCase):
    """A carried object that fell over, or a stacked one off its stack, is staged again."""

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
        ctx = types.SimpleNamespace(stage_objects=lambda *args: staged.append(args),
                                    body_of=lambda game, ref: {"rotation": self.about_y(next(tilt)), "game": game})
        return ctx, staged, stage_level

    def test_a_carried_object_that_fell_over_stages_every_object_again(self):
        ctx, staged, stage_level = self.staging([-90.0, 17.0, -0.3])
        stage_level(ctx, "carry_into_pile", [{"": i, "client": i + 100} for i in range(1, 14)], ["", "client"], "client")
        self.assertEqual(len(staged), 3)

    def test_still_fallen_after_every_try_is_inconclusive_naming_the_tilt(self):
        from coop_harness.actions.collisions import LEVEL_TRIES
        from coop_harness.errors import Inconclusive
        ctx, staged, stage_level = self.staging([-90.0] * LEVEL_TRIES)
        with self.assertRaisesRegex(Inconclusive, "tilted 90 degrees"):
            stage_level(ctx, "carry_into_pile", [{"": 1}], [""], "")
        self.assertEqual(len(staged), LEVEL_TRIES)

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
            {1: base, 2: {"position": [-310.2, 2037.9, 6992.5], "rotation": upside_down}},  # 47 u off, flipped
            {1: base, 2: {"position": [-263.0, 2035.0, 6976.4], "rotation": upright}},      # on floor, not stacked
            {1: base, 2: {"position": [-262.8, 2035.1, 6992.1], "rotation": upright}},      # stacked upright
        ]
        ctx, staged, stage_level = self.stack_staging(attempts)
        stage_level(ctx, "pile_carry_release", [{"": 1}, {"": 2}], [""], "")
        self.assertEqual(len(staged), 3)

    def test_still_off_its_stack_after_every_try_is_inconclusive_naming_where_it_lay(self):
        from coop_harness.actions.collisions import LEVEL_TRIES
        from coop_harness.errors import Inconclusive
        base = {"position": [-269.3, 2035.6, 6976.35], "rotation": [0.0, 0.0, 0.0, 1.0]}
        fallen = {"position": [-310.2, 2037.9, 6992.5], "rotation": [-0.315, -0.949, 0.013, -0.003]}
        ctx, staged, stage_level = self.stack_staging([{1: base, 2: fallen}] * LEVEL_TRIES)
        with self.assertRaisesRegex(Inconclusive, r"-310\.2.*2037\.9.*6992\.5"):
            stage_level(ctx, "pile_carry_release", [{"": 1}, {"": 2}], [""], "")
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


class SleptMoving(unittest.TestCase):
    @staticmethod
    def frames(*states):
        return [{"id": 7, "bodies": [{"awake": awake, "velocity": [speed, 0.0, 0.0]}]} for awake, speed in states]

    def test_a_falling_wheel_put_to_sleep_counts(self):
        self.assertEqual(metrics.slept_moving(self.frames((True, 0.0), (True, 90.0), (False, 0.0)), 7), 1)

    def test_havok_sleeping_a_still_body_does_not(self):
        self.assertEqual(metrics.slept_moving(self.frames((True, 40.0), (True, 1.0), (False, 0.0)), 7), 0)

    def test_havok_counting_a_rocking_body_still_does_not(self):
        # A let go wheel rocking at 21 units/s slept on counts 1, 6.
        frames = self.frames((True, 0.0), (True, 21.0), (False, 0.0))
        frames[2]["bodies"][0]["sleep"] = {"counts": [1, 6], "fastest": [0.54, 0.64]}
        self.assertEqual(metrics.slept_moving(frames, 7), 0)

    def test_a_body_that_landed_in_the_sleeps_frame_does_not(self):
        # A neighbour's placed rest woke a bucket, it dropped 0.33 units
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


class MoverSnaps(unittest.TestCase):
    """moves_and_watches' `steady` check (physics-sync.md, "The mover's until its rest")."""

    @staticmethod
    def path(xs):
        return [(i * 0.016, [x, 0.0, 0.0]) for i, x in enumerate(xs)]

    def test_a_fast_slide_slowing_down_is_steady(self):
        self.assertEqual(metrics.snaps(self.path([0, 8, 15, 21, 26, 30, 33, 35, 36, 36, 36])), [])

    def test_a_placed_rest_after_stopping_is_a_snap(self):
        self.assertEqual(metrics.snaps(self.path([0, 5, 9, 12, 12, 12, 22.1, 22.1, 22.1])), [(0.1, 10.1)])


if __name__ == "__main__":
    unittest.main()
