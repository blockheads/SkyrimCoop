"""Replay collision rounds and trap observations without an engine."""
import copy
import json
import unittest
from unittest.mock import MagicMock, Mock, call, patch

from .actions import collisions as actions
from .actions import physics
from .actions.traps import DARTS, Trap, TrapActions, trap_round
from .checks import Missing, collisions, traps
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios.physics import guest_push_mixed_like_vanilla


def one_poll(label, predicate, seconds, *, explain):
    if not predicate():
        raise TestFailure(f"{label}: {explain()}")


def context():
    return Mock(failure=TestFailure, cleanup_errors=[], wait_for=one_poll)


class VanillaTrials(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.vanilla = json.loads(actions.BASELINE.read_text())

    def runs(self, kind):
        """Use measured vanilla metrics. Pair each trial with the same resting positions."""
        trial = self.vanilla[kind]
        metrics = next(iter(trial["runs"].values()))
        runs = []
        for n, row in enumerate(metrics[:3]):
            places = [[i, 1, 0] for i in range(len(trial["items"]))]
            result = dict(objects=trial["items"], trace=f"trace{n}", host=copy.deepcopy(row), client=copy.deepcopy(row),
                          rests=dict(host=places, client=copy.deepcopy(places)))
            if "carried" in row:
                result["held_to_the_end"] = True
            if "released" in row:
                result["slept_moving"] = dict(host=0, client=0)
            runs.append(result)
        return runs

    def run_trial(self, kind, runs):
        ctx = context()
        ctx.collision_trial.side_effect = runs
        return actions.CollisionActions.expect_collision_like_vanilla(ctx, "client", kind)

    def play_matrix(self, spoil):
        """The scenario itself, each trial answered with vanilla's own measurements. `spoil` edits a row's rounds."""
        ctx, rows = context(), []

        def trials(walker, kind):
            runs = self.runs(kind)
            spoil(walker, kind, runs)
            rows.append((walker, kind))
            ctx.collision_trial.side_effect = runs
            actions.CollisionActions.expect_collision_like_vanilla(ctx, walker, kind)

        ctx.expect_collision_like_vanilla.side_effect = trials
        try:
            guest_push_mixed_like_vanilla.run(ctx)
        finally:
            ctx.unstage.assert_called_once()
            self.rows = rows
        return ctx

    def test_both_players_make_every_move_three_times(self):
        ctx = self.play_matrix(lambda *_: None)
        kinds = ("push_mixed", "tavern", "carry_into_pile", "drop_on_pile", "drop_on_bottles", "drop_wheel_on_wheels",
                 "pile_carry_release")
        self.assertEqual(self.rows, [(walker, kind) for kind in kinds for walker in ("client", "")])
        self.assertEqual(ctx.collision_trial.call_count, 3 * len(self.rows))
        event = ctx.observe.call_args.kwargs
        self.assertEqual(actions.vanilla_problems(json.loads(json.dumps(event["row"]))), event["differences"])

    def test_a_copy_may_run_its_lag_past_vanillas_longest_and_no_further(self):
        # push_mixed 20261221-145744: the guest's bucket moved 1.37 s in the middle round, its copy on the host 1.61 s.
        high = self.vanilla["push_mixed"]["ranges"]["0"]["seconds"][1]
        for extra, wrong in ((0.03, False), (0.29, False), (0.31, True)):
            runs = self.runs("push_mixed")
            for run in runs:
                run["walker"] = "client"
                run["host"]["0"]["seconds"] = high + extra
            row = dict(kind="push_mixed", ranges=self.vanilla["push_mixed"]["ranges"], rounds=3, runs=runs,
                       limits=dict(jump=15.0, turns=11.25))
            problems = actions.vanilla_problems(row)
            self.assertEqual(any("[host] object 0" in p and "seconds" in p for p in problems), wrong, (extra, problems))
            self.assertFalse(any(p.startswith("[client]") for p in problems), problems)

    def test_one_jump_fails_its_row_and_the_others_still_run(self):
        def jump(walker, kind, runs):
            if (walker, kind) == ("", "drop_on_pile"):
                runs[1]["client"]["all"]["jump"] = 1000

        with self.assertRaisesRegex(TestFailure, "^host drops a bucket on a pile: .*jump 1000") as failure:
            self.play_matrix(jump)
        self.assertEqual((failure.exception.verdict, len(self.rows)), ("FAIL", 14))

    def test_visible_turns_can_be_replayed_and_partial_counts_are_inconclusive(self):
        runs = self.runs("carry_into_pile")
        row = runs[0]["client"]["all"]
        row.update(turns=34, visible_turns=0, shake=0)
        self.run_trial("carry_into_pile", runs)
        row.update(visible_turns=7, shake=7)
        with self.assertRaisesRegex(TestFailure, "7 visible turns in one second"):
            self.run_trial("carry_into_pile", runs)
        for missing in (dict(shake=None), dict(visible_turns=3), dict(visible_turns=35), dict(shake=-1)):
            with self.subTest(missing=missing), self.assertRaises(Inconclusive):
                bad = copy.deepcopy(runs)
                bad[0]["client"]["all"].update(missing)
                self.run_trial("carry_into_pile", bad)

    def test_a_lost_row_is_inconclusive_unless_another_one_fails(self):
        def lose(walker, kind, runs):
            if kind == "tavern":
                runs[2]["host"]["all"] = None

        with self.assertRaisesRegex(Inconclusive, "guest walks through .* host walks through"):
            self.play_matrix(lose)

        def lose_and_part(walker, kind, runs):
            lose(walker, kind, runs)
            if kind == "push_mixed":
                runs[0]["rests"]["client"][0][0] += 3

        with self.assertRaisesRegex(TestFailure, "rests 3.0 units apart") as failure:
            self.play_matrix(lose_and_part)
        self.assertEqual(failure.exception.verdict, "FAIL")

    def test_a_crash_ends_the_matrix_at_once(self):
        def crash(*_):
            raise GameCrash("crashed")

        with self.assertRaises(GameCrash):
            self.play_matrix(crash)
        self.assertEqual(self.rows, [])

    def test_rests_sleeps_and_median_fall_are_independent_findings(self):
        kind = "drop_wheel_on_wheels"
        runs = self.runs(kind)
        runs[0]["client"]["released"]["fell"] = 0
        runs[1]["rests"]["client"][0][0] += 2
        self.run_trial(kind, copy.deepcopy(runs))
        runs[1]["client"]["released"]["fell"] = 0
        runs[2]["rests"]["client"][1][2] += 2.01
        runs[0]["slept_moving"]["host"] = 1
        with self.assertRaises(TestFailure) as failure:
            self.run_trial(kind, runs)
        for issue in ("round 1", "sleep", "round 3", "object 1", "fell 0.0"):
            self.assertIn(issue, str(failure.exception))

    def test_partial_pile_or_one_missing_round_cannot_pass(self):
        for key in ("rest", "count", "metric", "group", "sleep"):
            runs = self.runs("drop_on_pile")
            bad = runs[-1]
            if key == "rest":
                bad["rests"]["host"][4] = None
            elif key == "count":
                bad["rests"]["client"].pop()
            elif key == "metric":
                del bad["client"]["released"]["fell"]
            elif key == "group":
                bad["host"]["all"] = None
            else:
                del bad["slept_moving"]
            with self.subTest(key=key), self.assertRaises(Inconclusive):
                self.run_trial("drop_on_pile", runs)
        with self.assertRaises(Inconclusive):
            actions.CollisionActions.expect_collision_like_vanilla(context(), rounds=0)

    def test_interrupted_round_retains_earlier_jump_but_cannot_decide_a_median(self):
        runs = self.runs("push_line")
        runs[0]["client"]["0"]["moved"] = 10000
        with self.assertRaises(Inconclusive):
            self.run_trial("push_line", [runs[0], Inconclusive("trace full")])
        runs[0]["client"]["0"]["jump"] = 1000
        with self.assertRaisesRegex(TestFailure, "jump 1000") as failure:
            self.run_trial("push_line", [runs[0], Inconclusive("trace full")])
        self.assertEqual(failure.exception.verdict, "FAIL")
        self.assertNotIn("moved", str(failure.exception))

    def test_all_objects_must_have_the_same_frames_and_valid_velocities(self):
        entries = [dict(id=ref, t=i * 17000, position_3d=[i, 0, 0], bodies=[dict(awake=True, velocity=[60, 0, 0])])
                   for i in range(10) for ref in (6, 7)]
        objects = [{"": ref, "client": ref} for ref in (6, 7)]
        run = actions.measure_trial(context(), "stack_release", "client", objects, {"": entries, "client": entries},
                                    "trace", dict(position=[0, 0, 25]), [[9, 0, 0], [9, 0, 0]])
        self.assertEqual(run["client"]["released"]["fell"], 25)
        self.assertEqual(run["host"]["released"]["moved"], 9)
        self.assertFalse(collisions.round_problems(run, 2, actions.REST_APART, True))
        for bad in ([], entries[1:], entries[:-1], entries[:4]):
            with self.assertRaises(Missing):
                collisions.paths(bad, [6, 7], "host")
        del entries[0]["bodies"][0]["velocity"]
        with self.assertRaises(Missing):
            collisions.paths(entries, [6, 7], "host")

    def test_stage_uses_the_matching_host_position_for_the_guest(self):
        ctx = context()
        objects = [{"": 1, "client": 2}, {"": 3, "client": 4}]
        ctx.body_of.side_effect = [dict(awake=False, position=[x, 2035, 6976]) for x in (-243, -241, -193, -193)]
        actions.CollisionActions.stage_objects(ctx, "push_line", objects, ["", "client"])
        self.assertEqual(ctx.body_of.call_args_list, [call("", 1), call("client", 2), call("", 3), call("client", 4)])
        self.assertEqual(ctx.player_command.call_count, 2)
        ctx.body_of.side_effect = [dict(position=[0, 0, 0], awake=True)]
        with self.assertRaisesRegex(Inconclusive, "awake"):
            actions.CollisionActions.stage_objects(ctx, "push_line", objects, ["", "client"])
        self.assertEqual(ctx.body_of.call_count, 5)

    def test_relevel_stages_only_object_zero_at_low_lift_and_waits_for_both_rests(self):
        def few_polls(label, predicate, seconds, *, explain):
            for _ in range(3):
                if predicate():
                    return
            raise TestFailure(f"{label}: {explain()}")

        ctx = Mock(failure=TestFailure, cleanup_errors=[], wait_for=few_polls)
        objects = [{"": 0x10 + i, "client": 0x20 + i} for i in range(13)]
        rest_pos = [-273.0, 2035.0, 6976.35]
        # Guest is still awake at rest_pos on the first poll, then rests on the second.
        ctx.body_of.side_effect = [
            dict(awake=False, position=rest_pos),
            dict(awake=True, position=rest_pos),
            dict(awake=False, position=rest_pos),
        ]
        actions.CollisionActions.stage_objects(
            ctx, "carry_into_pile", objects, ["", "client"], only=(0,), lift=actions.RELEVEL_LIFT
        )
        console_cmds = [c.args[1] for c in ctx.console_on.call_args_list]
        self.assertEqual(console_cmds, [
            "10.setangle x 0", "10.setangle y 0", "10.setangle z 0",
            "10.setpos x -273", "10.setpos y 2035", f"10.setpos z {int(actions.LANE['from'][2] + actions.RELEVEL_LIFT)}",
        ])
        self.assertEqual(ctx.player_command.call_args_list, [call("", {"cmd": "wake", "ref": 0x10})])
        self.assertEqual(ctx.body_of.call_args_list, [call("", 0x10), call("client", 0x20), call("client", 0x20)])

    def test_drop_lifts_before_approach_and_pile_return_lifts_after_walk(self):
        for kind, expected in (("drop_on_pile", ["turn_to", "carry", "carry"]),
                               ("pile_carry_release", ["carry", "carry", "turn_to", "carry"])):
            ctx = context()
            ctx.local_player.side_effect = lambda _: {"grabbed": 0 if ctx.tap.called else 8}
            ctx.body_of.return_value = {"position": [0, 0, 80]}
            ctx.camera_view.return_value = [0, 0, 15]
            objects = [{"client": 7}, {"client": 8}]
            actions.walk_trial(ctx, "client", kind, objects, "client")
            methods = [m[0] for m in ctx.method_calls if m[0] in ("turn_to", "carry")]
            self.assertEqual(methods, expected)
            ctx.grab.assert_called_once_with("client", 7 if kind == "drop_on_pile" else 8)
            ctx.tap.assert_called_once_with("client", "activate")

    def test_walker_cannot_move_nothing_or_lose_the_bucket_before_release(self):
        self.assertEqual(collisions.movement({"host": [0, 1], "guest": [1, 0]}), [])
        self.assertEqual(len(collisions.movement({"host": [0], "guest": [0.99]})), 2)
        ctx = context()
        ctx.local_player.return_value = dict(grabbed=0)
        with self.assertRaisesRegex(TestFailure, "grabbed"):
            actions.walk_trial(ctx, "guest", "carry_into_pile", [{"client": 5}], "client")
        ctx.tap.assert_not_called()

    def test_vanilla_comparison_requires_the_saved_ranges(self):
        with patch.object(actions, "BASELINE") as path:
            path.read_text.return_value = '{"push_line":{"items":["ref:32AFE","ref:32AFF"],"ranges":{}}}'
            with self.assertRaisesRegex(Inconclusive, "vanilla"):
                self.run_trial("push_line", [])


class TraceLifecycle(unittest.TestCase):
    def setUp(self):
        self.ctx = context()
        self.refs = {"": [1], "client": [2]}
        self.rows = {"": [], "client": []}
        self.rpc = self.ctx.game.return_value.rpc
        self.good = dict(ok=True, dropped=0, entries=[])
        folder = patch.object(physics, "TRACES", MagicMock())
        self.addCleanup(folder.stop)
        folder.start()

    def test_partial_start_stops_both_even_if_first_stop_raises(self):
        self.rpc.side_effect = [self.good, dict(error="refused"), RuntimeError("stop"), self.good]
        with self.assertRaisesRegex(Inconclusive, "refused"):
            with physics.record_bodies(self.ctx, "trial", self.refs, self.rows):
                self.fail("start failed")
        self.assertEqual([c.args[0].get("stop") for c in self.rpc.call_args_list], [None, None, True, True])
        self.assertEqual(str(self.ctx.cleanup_errors[0]), "stop")

    def test_a_lost_drain_keeps_the_partial_trace_and_cannot_pass(self):
        self.rpc.side_effect = [self.good, self.good, dict(ok=False, dropped=5, entries=[1]), self.good,
                                self.good, dict(self.good, entries=[2])]
        with self.assertRaisesRegex(Inconclusive, "dropped 5"):
            with physics.record_bodies(self.ctx, "trial", self.refs, self.rows) as (_, drain):
                drain()
        self.assertEqual(self.rows, {"": [1], "client": [2]})

    def test_a_stop_error_cannot_hide_the_action_failure(self):
        self.rpc.side_effect = [self.good, self.good, None, self.good]
        with self.assertRaisesRegex(GameCrash, "crashed"):
            with physics.record_bodies(self.ctx, "trial", self.refs, self.rows):
                raise GameCrash("crashed")
        self.assertTrue(self.ctx.observe.call_args.kwargs["row"]["gaps"])


class TrapEvidence(unittest.TestCase):
    def test_small_burn_steps_add_up_but_a_walk_resets_the_reference(self):
        trial = dict(before=100, actions=[99.6], watch=[99.4, 99.1, 98.9, 100, 99.5])
        self.assertEqual(traps.damage(trial), [0.7])
        trial["actions"] = [99.2, 98.4]
        trial["watch"] = [98.4]
        self.assertEqual(traps.damage(trial), [0.8, 0.8])
        for watch in ([], [None], [False], [float("nan")]):
            with self.assertRaises(Missing):
                traps.damage(dict(trial, watch=watch))

    def test_darts_need_one_hit_other_traps_need_every_round_and_no_empty_pass(self):
        miss = dict(before=100, actions=[], watch=[99.5])
        hit = dict(miss, watch=[99.2])
        row = dict(results=[miss, hit, miss], rounds=3, least=1)
        self.assertFalse(traps.hurt(row))
        self.assertFalse(traps.hurt(dict(row, results=[hit, miss, {}])))
        with self.assertRaises(Missing):
            traps.hurt(dict(row, results=[miss, miss, {}]))
        self.assertTrue(traps.hurt(dict(row, results=[miss, miss, {}], least=2)))
        self.assertIn("1, 3", traps.hurt(dict(row, least=3))[0])
        self.assertTrue(traps.hurt(dict(row, results=[miss] * 3)))
        with self.assertRaises(Missing):
            traps.hurt(dict(row, results=[]))

    def test_walk_and_lever_inputs_are_once_and_diagnostics_use_one_event_window(self):
        ctx = context()
        ctx.player_health.side_effect = [100, 99.2, 98.4, 98.3, 98.4]
        ctx.other_player_form.return_value = 7
        ctx.actor_place.return_value = dict(position=[1, 2, 3])
        events = [dict(kind="trap_hit", target=7, type=2), dict(kind="hit", target=20, cause=0)]
        ctx.engine_events.side_effect = [([], 10), ([], 15), (events, 12), (events, 17)]
        with patch.object(physics.time, "monotonic", side_effect=[0, 1, 5]), patch.object(physics.time, "sleep"):
            result = trap_round(ctx, "client", None, 0, None, None, "78EE0", "FDA6B", 35, 4)
        self.assertEqual(result["hits"], [0.8, 0.8])
        self.assertEqual(result["samples"], [100, 99.2, 98.4, 98.3])
        self.assertEqual(result["guest"], ["7:hit"])
        self.assertEqual(result["struck"]["host"], ["14 by 0"])
        ctx.reach.assert_called_once_with("client", "FDA6B", 35, False)
        ctx.use.assert_called_once_with("", "trap_lever")
        self.assertEqual(ctx.engine_events.call_count, 4)

    def test_trap_restores_health_and_regeneration_after_an_interruption(self):
        ctx = context()
        ctx.put_player.side_effect = Inconclusive("no floor")
        with self.assertRaisesRegex(Inconclusive, "floor"):
            Trap(ctx, DARTS).set_off(victim="guest", by="guest")
        for line in ("player.modav healrate 0.7", "player.setav health 100"):
            self.assertIn(call("client", line), ctx.console_on.call_args_list)

    def test_horse_keeps_first_health_and_rejects_a_second_hit_during_copy_wait(self):
        for causes in ([0], [0, 0]):
            ctx = context()
            ctx.player_snapshot.return_value = dict(placement=dict(position=[0, 0, 0], rotation=[0, 0, 0]))
            ctx.resolve.side_effect = [17, 27]
            ctx.place_object.return_value = dict(host=8, guest=9)
            ctx.actor_state.side_effect = [dict(values=dict(health=h)) for h in (100, 95, 95.9, 94)]
            events = [dict(kind="hit", target=17, cause=c) for c in causes]
            ctx.engine_events.side_effect = [([], 0), ([], 0), (events[:1], 1), ([], 0),
                                             (events, len(events)), ([], 0)]
            if len(causes) == 1:
                self.assertEqual(TrapActions.rider_meets_trap(ctx, "client", "horse"), dict(before=100, after=95))
            else:
                with self.assertRaisesRegex(TestFailure, "exactly one"):
                    TrapActions.rider_meets_trap(ctx, "client", "horse")
            ctx.hold_key.assert_called_once_with("client", "w", 4.0)
        self.assertTrue(traps.horse_copy(dict(owner=95, copy=96)))
        self.assertEqual(len(traps.horse_hurt(dict(before=100, health=99.5, causes=[7]))), 2)

    def test_lost_events_cannot_prove_a_single_hit(self):
        ctx = context()
        ctx.engine_events.return_value = ([dict(kind="hit", target=1, cause=0)], 17)
        with self.assertRaisesRegex(Inconclusive, "incomplete engine events"):
            physics.events_since(ctx, "client", 15)

    def test_rocks_match_motion_and_place_on_guest_and_against_preload(self):
        host = {"1A": dict(motion=4, position=[0, 0, 0])}
        pair = dict(host=host, guest={"1A": dict(motion=4, position=[0, 0, 20])})
        self.assertFalse(traps.as_host(pair, 20, host))
        self.assertIn("no body in the guest", traps.as_host(dict(pair, guest={"1A": None}), 20)[0])
        with self.assertRaises(Missing):
            traps.as_host(dict(pair, host={"1A": None}), 20)
        pair["guest"]["1A"].update(motion=2, position=[0, 0, 21])
        self.assertEqual(len(traps.as_host(pair, 20, pair["guest"])), 4)
        with self.assertRaises(Missing):
            traps.as_host(dict(host={}, guest={}), 20)


class FloorKeptApart(unittest.TestCase):
    def test_a_kept_floor_leaves_the_baseline_alone(self):
        import gzip
        import pathlib
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            home = pathlib.Path(folder)
            trace = home / "trace"
            trace.mkdir()
            sample = {"id": 7, "t": 0, "position": [0, 0, 0], "position_3d": [0, 0, 0]}
            (trace / "bodies.json").write_text(json.dumps({"objects": [{"": 7}], "samples": {"": [sample]}}))
            ctx = context()
            ctx.collision_trial.return_value = {"host": {"0": {"moved": 1.0, "seconds": 1.0, "peak": 1.0, "jump": 0.0}},
                                                "trace": str(trace)}
            baseline = Mock()
            with patch.object(actions, "ROOT", home), patch.object(actions, "baseline_paths", lambda: home / "paths"), \
                 patch.object(actions, "BASELINE", baseline):
                result = actions.CollisionActions.collision_baseline(ctx, "drop_on_bottles", rounds=2, keep_to="beside")
            kept = json.loads(gzip.decompress((home / "floors/drop_on_bottles-beside.json.gz").read_bytes()))
            self.assertEqual(result["rounds"], 2)
            self.assertEqual(len(kept["kept"]), 2)
            baseline.write_text.assert_not_called()
            baseline.read_text.assert_not_called()


class Dropping(unittest.TestCase):
    def test_an_object_still_asleep_in_the_air_is_woken_again_each_second_and_never_once_it_fell(self):
        spot = [-198.0, 2035.0, 6984.0]
        air, moving = dict(awake=False, position=spot), dict(awake=True, position=spot)
        floor = dict(awake=False, position=[-198.0, 2035.0, 6976.3])
        ctx = context()
        now = [0.0]
        with patch.object(actions.time, "monotonic", side_effect=lambda: now[0]):
            read = actions.dropping(ctx, 0x871, spot)
            for at, body, wakes in ((0.5, air, 0), (1.5, air, 1), (2, air, 1), (3, air, 2), (5, moving, 2), (6, floor, 2), (7, None, 2)):
                now[0], ctx.body_of.return_value = at, body
                self.assertEqual((read(), ctx.player_command.call_count), (body, wakes))
        ctx.player_command.assert_called_with("", dict(cmd="wake", ref=0x871))


class Release(unittest.TestCase):
    def test_a_hand_already_open_is_not_tapped_and_a_taken_object_is_named(self):
        ctx = context()
        ctx.local_player.return_value = dict(grabbed=0)
        actions.release(ctx, "client", 0xDBC)
        ctx.tap.assert_not_called()
        held = iter([dict(grabbed=0xDBC), dict(grabbed=0)])
        ctx.local_player.side_effect = lambda _: next(held)
        ctx.body_of.return_value = None
        with self.assertRaisesRegex(actions.Taken, "took it"):
            actions.release(ctx, "client", 0xDBC)
        ctx.tap.assert_called_once_with("client", "activate")

    def test_a_round_whose_release_took_the_object_is_played_again(self):
        vanilla = VanillaTrials()
        vanilla.vanilla = json.loads(actions.BASELINE.read_text())
        runs = vanilla.runs("carry_into_pile")
        for taken, outcome in ((2, None), (3, actions.Taken)):
            ctx = context()
            ctx.collision_trial.side_effect = [actions.Taken("took it")] * taken + runs
            if outcome:
                with self.assertRaises(outcome):
                    actions.CollisionActions.expect_collision_like_vanilla(ctx, "client", "carry_into_pile")
            else:
                actions.CollisionActions.expect_collision_like_vanilla(ctx, "client", "carry_into_pile")
            self.assertEqual(ctx.collision_trial.call_count, 3 if outcome else taken + 3)


class GrabAndStackAim(unittest.TestCase):
    def test_collision_trial_faces_the_grabbed_wheel_for_a_stack(self):
        for kind, expected_face in (("stack_release", 8), ("drop_on_pile", None)):
            ctx = context()
            count = len(actions.TRIALS[kind]["items"])
            objects = [{"": 10 + i, "client": 7 + i} for i in range(count)]
            ctx.collision_objects.return_value = objects
            with patch.object(actions, "stage_level"), patch.object(actions, "place_before") as placed, \
                 patch.object(actions, "record_bodies") as rec, patch.object(actions, "walk_trial", return_value={}), \
                 patch.object(actions, "wait_for_pile", return_value={"client": [[0, 0, 0]] * count}), \
                 patch.object(actions, "measure_trial", return_value={"ok": True}):
                rec.return_value.__enter__.return_value = ("trace", lambda: None)
                actions.CollisionActions.collision_trial(ctx, "client", kind)
            placed.assert_called_once()
            self.assertEqual(placed.call_args.args[:3], (ctx, "client", 7))
            if expected_face is not None:
                ctx.face.assert_called_once_with("client", expected_face)
            else:
                ctx.face.assert_not_called()

    def test_a_failed_grab_lets_go_of_an_accidental_hold_before_failing(self):
        from .actions.play import PlayActions
        ctx = context()
        ctx.resolve.return_value = 0xDBD
        ctx.player_command.return_value = {"crosshair": 0xDBD}
        ctx.act.side_effect = TestFailure("[client] grabs DBD: timeout, holding not reached: holds DBC")
        held = [0xDBC]
        waited = []
        ctx.local_player.side_effect = lambda _: {"grabbed": held[0]}
        ctx.tap.side_effect = lambda _who, _btn: held.__setitem__(0, 0)
        ctx.wait_for = lambda _what, pred, _s, **_: waited.append(pred())
        with self.assertRaisesRegex(TestFailure, "holds DBC"):
            PlayActions.grab(ctx, "client", 0xDBD)
        ctx.tap.assert_called_once_with("client", "activate")
        self.assertEqual(waited, [True, True])

        # Nothing held on failure: do not tap Activate (could pick up or activate something).
        ctx2 = context()
        ctx2.resolve.return_value = 0xDBD
        ctx2.player_command.return_value = {"crosshair": 0xDBD}
        ctx2.act.side_effect = TestFailure("holding not reached: holds nothing")
        ctx2.local_player.return_value = {"grabbed": 0}
        with self.assertRaisesRegex(TestFailure, "holds nothing"):
            PlayActions.grab(ctx2, "client", 0xDBD)
        ctx2.tap.assert_not_called()

        # A crash propagates immediately without touching the game.
        ctx3 = context()
        ctx3.resolve.return_value = 0xDBD
        ctx3.player_command.return_value = {"crosshair": 0xDBD}
        ctx3.act.side_effect = GameCrash("crashed")
        with self.assertRaisesRegex(GameCrash, "crashed"):
            PlayActions.grab(ctx3, "client", 0xDBD)
        ctx3.local_player.assert_called_once()  # the handler's bytes, read before the press
        ctx3.tap.assert_not_called()


class GrabAim(unittest.TestCase):
    def test_a_grab_waits_for_the_crosshair_and_names_what_it_is_on(self):
        from .actions.play import PlayActions
        # 20261221-225327: the host's grab held Activate 3 s and caught nothing, with no word of what it aimed at.
        for crosshair, words in ((0x81A, "the crosshair is on 81A, not DBD"), (0, "the crosshair is on nothing, not DBD")):
            ctx = context()
            ctx.resolve.return_value = 0xDBD
            ctx.player_command.return_value = {"crosshair": crosshair}
            with self.assertRaisesRegex(TestFailure, words):
                PlayActions.grab(ctx, "", 0xDBD)
            ctx.act.assert_not_called()


class PileRest(unittest.TestCase):
    def test_a_pile_that_never_rests_names_the_object_that_moved(self):
        # guest-push-mixed 20261221-221913: 45 s of "stationary for 0.00s" without the object that kept moving.
        ctx = Mock()
        reads = iter(range(100))

        def world_state(game, ids):
            n = next(reads)
            return {i: {"collision": [{"position": [0.0, 0.0, 6976.0 + (n % 2) * (i == 11)]}]} for i in ids}

        def wait_for(description, ok, seconds, explain):
            for _ in range(6):
                if ok():
                    return
            raise TestFailure(explain())

        ctx.world_state.side_effect, ctx.wait_for = world_state, wait_for
        with self.assertRaisesRegex(TestFailure, r"stationary for 0\.00s, expected 1s \(last moved: \[host\] B by 1\.00\)"):
            actions.wait_for_pile(ctx, [""], [{"": 10}, {"": 11}], lambda: None)
