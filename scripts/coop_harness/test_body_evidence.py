"""Small, replayable samples of loose bodies, ragdolls and shared references."""
import contextlib
import io
import itertools
import json
import math
from pathlib import Path
import tempfile
import unittest
from unittest.mock import MagicMock, Mock, call, patch

from .actions import physics as actions
from .checks import Missing, bodies
from .errors import GameCrash, Inconclusive, TestFailure
from .actions import held_bucket, leveled_loot, native_physics, ragdolls, world_changes
from .common import FIREBOLT, HOME_CELL, WORLD_CHANGES
from .commands import Commands
from .comparisons import Row, collision_difference, differing, world_rows
from .offline import Failed, offline, polls
from .scenarios.combat import ragdoll_lies_as_host
from .scenarios.items import guest_loots_hosts_roll, world_changes_reach_guest
from .scenarios.physics import guest_holds_into_npc, native_physics as native_physics_scenario


def part(x=0, **changes):
    return dict(dict(position=[x, 0, 0], rotation=[0, 0, 0, 1], bone=[x, 0, 0], awake=False, motion=2, in_world=True), **changes)


def tankard(**changes):
    return dict(dict(native_item=12, native_quantity=1, native_present=True, item=12, expected=0,
                     carried=0, carried_base=1, expected_base=1, held=False, holder=0, known=True,
                     present=True, quantity=1, body=[1, 2, 3], rotation=[0, 0, 0, 1], speed=0, turn_speed=0,
                     physics=dict(writer=1, rest=True, action=9, tick=900)), **changes)


class LooseBodies(unittest.TestCase):
    def test_release_and_reliable_rest_compare_every_field_and_final_action(self):
        right = {"host": tankard(), "guest": tankard()}
        self.assertEqual(bodies.reliable_rest(right, 8, 13, 9), [])
        self.assertTrue(bodies.flight(right, 2))
        for item in right.values():
            item["physics"].update(writer=2, rest=False)
        self.assertEqual(bodies.flight(right, 2), [])
        right["host"]["physics"]["action"] = 0
        self.assertEqual(len(bodies.flight(right, 2)), 2)

        rows = dict(host=tankard(holder=5, speed=2), guest=tankard(turn_speed=0.1, rotation=[0, 0, 1, 0], body=[9, 0, 6]))
        problems = bodies.reliable_rest(rows, 8, 14, 10)
        for field in ("rest action", "holder", "speed", "turn_speed", "fell", "apart", "rad"):
            self.assertIn(field, " ".join(problems))

    def test_missing_tick_body_or_non_finite_read_is_inconclusive(self):
        for change in (dict(physics={}), dict(speed=math.nan), dict(body=[]), dict(rotation=[1]), dict(holder=False)):
            with self.subTest(change=change), self.assertRaises(Missing):
                bodies.reliable_rest(dict(host=tankard(), guest=tankard(**change)), 8, 13)
        self.assertTrue(bodies.displaced(part(5), [0, 0, 0], 5))
        self.assertFalse(bodies.displaced(part(5.01), [0, 0, 0], 5))

    def test_keyframed_hold_compares_both_bodies_once_and_always_releases_movement(self):
        ctx = offline(1)
        ctx.clear_way.return_value = 180
        ctx.my_position.return_value = [0, -121, 0]
        ctx.body_of.side_effect = [part(20, group=8), part()]
        with self.assertRaisesRegex(Failed, "position .*still simulated"):
            actions.throw_while_walking(ctx, "client", 10, [0, 0, 0], [0, 10, 0])
        self.assertEqual(ctx.body_of.call_args_list, [call("", 10), call("client", 10)])
        ctx.release.assert_called_once_with("client", "back")
        ctx.tap.assert_not_called()

    def test_a_thrown_body_is_simulated_again_after_the_thrower_s_body_lies_still(self):
        # The guest's ladle fell 68 units and slept 2.04 s after the let-go; the
        # host had its rest 0.98 s later, 3.03 s after the let-go, and until then steered it in the played group.
        held = part(motion=3, group=21, awake=True)
        steered = part(motion=3, group=bodies.PLAYED_GROUP, awake=True)
        still, simulated = part(motion=3, group=21), part(motion=3, group=8)
        for after, error in (([held], "lies still .*body awake"), ([still, steered], "simulated again .*steered"),
                             ([still, simulated], None)):
            with self.subTest(after=after):
                ctx = offline(1)
                ctx.clear_way.return_value = 180
                ctx.my_position.return_value = [0, -121, 0]
                ctx.local_player.return_value = dict(grabbed=0)
                ctx.body_of.side_effect = [steered, held, *after]
                if error:
                    with self.assertRaisesRegex(Failed, error):
                        actions.throw_while_walking(ctx, "client", 10, [0, 0, 0], [0, 10, 0])
                else:
                    actions.throw_while_walking(ctx, "client", 10, [0, 0, 0], [0, 10, 0])
                self.assertEqual(ctx.body_of.call_args_list[2:], [call("client", 10), call("", 10)][:len(after)])
                # The player stops walking once its hand is open: the fall and the rest are waited for standing.
                calls = ctx.method_calls
                reads = [n for n, made in enumerate(calls) if made == call.body_of("client", 10)]
                self.assertLess(calls.index(call.release("client", "back")), reads[1])

    def test_a_held_copy_is_keyframed_or_steered_by_the_holder_s_game(self):
        # The host showed the guest's ladle 0.5 units from the hand, asleep,
        # motion 3 in the played group: steered there, as the rewrite holds another game's body.
        held = part(motion=3, group=21, awake=True)
        for shown, error in ((part(0.5, motion=3, group=bodies.PLAYED_GROUP), None), (part(0.5, motion=4, group=8), None),
                             (part(0.5, motion=3, group=8), "still simulated"),
                             (part(20, motion=3, group=bodies.PLAYED_GROUP), "position")):
            with self.subTest(shown=shown):
                problems = bodies.follows_hold(dict(shown=shown, held=held), {1, 2, 3, 6})
                self.assertEqual(bool(problems), bool(error), problems)
                if error:
                    self.assertRegex(" ".join(problems), error)
        self.assertEqual(bodies.simulated(part(motion=3, group=8), {1, 2, 3, 6}), [])
        self.assertRegex(" ".join(bodies.simulated(part(motion=3, group=bodies.PLAYED_GROUP), {1, 2, 3, 6})), "steered")
        self.assertRaises(Missing, bodies.simulated, part(motion=3), {1, 2, 3, 6})

    def test_an_empty_put_back_reading_cannot_restore_an_object(self):
        ctx = offline(1)
        ctx.world_state.return_value = {}
        with self.assertRaises(Inconclusive):
            actions.PhysicsActions.put_back(ctx, {2: ([0, 0, 0], [0, 0, 0])})
        ctx.world_state.assert_called_once_with("", [2])


class BucketChecks(unittest.TestCase):
    def test_a_set_down_bucket_keeps_a_fall_the_other_game_later_corrected(self):
        ctx = offline(1)
        bucket = native_physics.Bucket(ctx, {"": 5, "client": 6})
        ctx.body_of.side_effect = [part(), part(1)]
        bucket.expect_rests_on_both_games()
        self.assertEqual(bucket.rest, [0, 0, 0])
        fallen = part(position=[1, 0, -40])
        for last, verdict in ((part(1), Failed), (None, Inconclusive)):
            ctx.body_of.side_effect = [fallen if verdict is Failed else None, last, part()]
            with (patch.object(native_physics.time, "monotonic", side_effect=[0, 0, 0, 5, 5, 11]),
                  patch.object(native_physics.time, "sleep"), self.assertRaises(verdict) as failure):
                bucket.expect_stays_there()
            self.assertIs(type(failure.exception), verdict)

    def test_the_host_lets_go_of_the_bucket_it_carried(self):
        # release() takes the held object.
        ctx = offline(1)
        bucket = native_physics.Bucket(ctx, {"": 5, "client": 6})
        with patch.object(native_physics, "grab"), patch.object(native_physics, "release") as release:
            bucket.host_sets_down()
        release.assert_called_once_with(ctx, "", 5)

    def test_a_thrown_ladle_is_judged_by_the_throwers_frames_and_rest(self):
        ctx = offline(1)
        ctx.moves_and_watches.return_value = dict(object="1F", rest=[0, 0, 0], snaps=[])
        with native_physics.loose_ladle(ctx) as ladle:
            ladle.guest_throws_while_walking()
            ladle.expect_smooth_flight()
            ctx.body_of.side_effect = [part(1.9), part(2), None]
            ladle.expect_rests_on_both_games()
            with self.assertRaisesRegex(Failed, "2.0 from the rest"):
                ladle.expect_rests_on_both_games()
            with self.assertRaises(Inconclusive):
                ladle.expect_rests_on_both_games()
            ladle.snaps = [(0.4, 10.2)]
            with self.assertRaisesRegex(Failed, "jumped"):
                ladle.expect_smooth_flight()
        ctx.moves_and_watches.assert_called_once_with("client", how="throw", name="ladle")
        ctx.unstage.assert_called_once()

    def test_the_throw_round_stops_at_a_bad_flight_before_the_bucket(self):
        ctx = offline(1)
        ctx.moves_and_watches.return_value = dict(object="1F", rest=[0, 0, 0], snaps=[(1, 9)])
        with patch.object(native_physics, "shared_bucket") as bucket, self.assertRaisesRegex(Failed, "jumped"):
            native_physics_scenario.throw_and_set_down(ctx)
        bucket.assert_not_called()
        ctx.unstage.assert_called_once()

    def test_the_bucket_rests_on_both_games_and_is_removed_even_if_its_twin_never_shows(self):
        host, guest = 0xFF000010, 0xFF000020
        ctx = offline(1)
        ctx.place_object.return_value = dict(host=host, guest=guest)
        ctx.world_state.return_value = {host: dict(position=[0, 0, 0])}
        ctx.local_player.return_value = {"grabbed": 0}
        ctx.load_home.return_value, ctx.stage_spot.return_value = dict(position=[0, 0, 0]), [10, 0, 0]
        ctx.body_of.return_value = part()
        with self.assertRaisesRegex(TestFailure, "the swing went wrong"), held_bucket.shared_bucket(ctx) as forms:
            self.assertEqual(forms, {"": host, "client": guest})
            raise TestFailure("the swing went wrong")
        ctx.unstage.assert_called_once_with()
        ctx.place_object.side_effect = TestFailure("no twin")
        with self.assertRaisesRegex(TestFailure, "no twin"), held_bucket.shared_bucket(ctx):
            self.fail("the guest shows no bucket")
        self.assertEqual(ctx.unstage.call_count, 2)

    def test_both_players_swing_and_press_with_their_own_bucket(self):
        hold = dict(status="done", frame=2, series=[[10, 19, 60, 90], [20, 20, 60, 90]])
        for fault, near, verdict, text in ((None, 19, None, ""), ([[10, 90], [20, 79]], 19, Failed, "fell 1 times"),
                                           ([], 19, Inconclusive, "no watch samples"),
                                           (None, 35.5, Inconclusive, "never reached her in the swing: nearest 35.5")):
            done = dict(status="done", frame=2, series=[[1, 90, 60], [2, near, 60]])
            ctx = offline(1)
            ctx.spawn_host_npc.return_value = (1, 2, 3)
            ctx.my_position.return_value, ctx.body_of.return_value = [0, 0, 0], part(40)
            ctx.load_home.side_effect = lambda game: dict(position=[game])
            ctx.host_npc_state.return_value = dict(position=[0, 0, 0])
            ctx.actors_on.return_value = {"3": dict(actual=[0, 0, 0])}
            ctx.act.return_value = done
            shown = dict(status="done", frame=2, series=[[10, 90], [20, 90]] if fault is None else fault)
            ctx.act_both.side_effect = lambda specs, **kw: {
                game: shown if "watches" in spec["name"] else hold for game, spec in specs.items()}
            with (patch.object(held_bucket, "shared_bucket") as bucket,
                  patch.object(held_bucket.bodies, "stood", return_value=[])):
                bucket.return_value.__enter__.return_value = {"": 5, "client": 6}
                bucket.return_value.__exit__.return_value = False
                if verdict:
                    with self.assertRaisesRegex(verdict, text) as failure:
                        guest_holds_into_npc.run(ctx)
                    self.assertIs(type(failure.exception), verdict)
                    self.assertEqual(next(row["row"]["swing"] for row in ctx.samples if "frame by frame" in row["description"]), done)
                else:
                    guest_holds_into_npc.run(ctx)
                    # The bystander is home before each swing.
                    self.assertEqual([c.args for c in ctx.put_player.call_args_list],
                                     [("", [""]), ("", [""]), ("client", ["client"]), ("client", ["client"])])
                    self.assertEqual([c.args for c in ctx.grab.call_args_list],
                                     [("client", 6), ("client", 6), ("", 5), ("", 5)])
                    self.assertEqual(ctx.act_both.call_count, 2)
                    self.assertEqual(ctx.remove_host_npc.call_count, 4)
                self.assertFalse(ctx.cleanup_errors)

    def test_sideways_and_vertical_snap_back_cannot_hide_in_a_ten_second_watch(self):
        rest = dict(seconds=0, **part())
        row = dict(rest=[0, 0, 0], watch=[rest, dict(rest, position=[0, 0, -5])], placer=[1, 2, 3])
        self.assertFalse(bodies.stayed_put(row))
        row["watch"] = [rest, dict(rest, position=[5, 0, -1]), dict(rest, position=[0, 0, -6]), rest]
        self.assertEqual(len(bodies.stayed_put(row)), 2)
        with self.assertRaises(Missing):
            bodies.stayed_put(dict(row, watch=[]))

    def test_capsule_clearance_and_two_separate_drops_survive_a_clean_last_frame(self):
        def judge(*actions):
            return bodies.outside_capsule(bodies.swing_measurements(*actions, 128), 15, 21)
        swing = dict(frame=2, series=[[1, 1, 128], [2, 15, 50]])
        self.assertFalse(judge(swing, None, None))
        pressed = dict(frame=4, series=[[t, 14, 20, 100] for t in (11, 21, 31, 41)])
        shown = dict(frame=4, series=[[10, 89], [20, 90], [30, 80], [40, 100]])
        result = bodies.swing_measurements(swing, pressed, shown, 128)
        self.assertEqual((result["falls"], result["worst"], result["matched"]), (2, 20, 4))
        self.assertEqual(len(bodies.outside_capsule(result, 15, 21)), 2)
        for bad in ({}, dict(frame=2, series=[[10, 90]]), dict(frame=1, series=[[10, None]])):
            with self.assertRaises(Missing):
                judge(swing, dict(frame=1, series=[[10, 20, 10, 99]]), bad)

    def test_a_bucket_is_in_her_once_it_stays_three_frames(self):
        def judge(*offs, over=100):
            swing = dict(frame=len(offs), series=[[i, off, over] for i, off in enumerate(offs)])
            return bodies.outside_capsule(bodies.swing_measurements(swing, None, None, 128), 15, 21)
        for pressed_in in ((19, 14.9, 19), (19, 14, 14, 19), (14, 14, 19, 14, 14, 18)):
            self.assertEqual(judge(*pressed_in), [])
        for sank in ((19, 14.9, 14, 14.9, 19), (19, 12, 6, 1.8, 1.8), (19, 14, 14, 14)):
            self.assertEqual(len(judge(*sank)), 1)

    def test_a_bucket_that_never_reaches_her_proves_nothing(self):
        def judge(swing, *held):
            pressed = dict(frame=len(held), series=[[10 + i, off, 100, 99] for i, off in enumerate(held)])
            shown = dict(frame=1, series=[[10, 99]])
            both = (pressed, shown) if held else (None, None)
            return bodies.outside_capsule(bodies.swing_measurements(dict(frame=1, series=[[1, *swing]]), *both, 128), 15, 21)
        self.assertFalse(judge((19, 100), 18.7, 21.5))
        for legs, why in ((((34.4, 101),), "the swing: nearest 34.4"), (((19, 130),), "the swing: nearest None"),
                          (((19, 100), 28.3, 69), "the hold: nearest 28.3")):
            with self.subTest(why=why), self.assertRaisesRegex(Missing, why):
                judge(*legs)

    def test_refusal_requires_both_checked_actions(self):
        done = dict(status="done")
        self.assertFalse(bodies.exclusive(dict(host=done, guest=done)))
        dropped = dict(status="failed", reason="holding broke", frame=7)
        self.assertEqual(len(bodies.exclusive(dict(host=dropped, guest=dropped))), 2)
        with self.assertRaises(Missing):
            bodies.exclusive(dict(host=done))


class RagdollChecks(unittest.TestCase):
    def test_matching_requires_simulation_sleep_pose_and_visible_bones(self):
        rest = dict(dead=True, parts=[part()])
        self.assertFalse(bodies.ragdoll_rest(rest, {2}))
        self.assertEqual(len(bodies.ragdoll_rest(dict(rest, parts=[part(awake=True, motion=4)]), {2})), 2)
        self.assertRegex(str(bodies.ragdoll_rest(dict(dead=False, parts=[part(in_world=False)]), {2})), "in the physics world")
        row = dict(rest=rest, copy=dict(dead=True, parts=[part(2, bone=[10, 0, 0])]))
        self.assertEqual(bodies.lying(row, 10), [])
        row["copy"] = dict(dead=False, parts=[part(3, rotation=[1, 0, 0, 0], bone=[19, 0, 0])])
        self.assertEqual(len(bodies.lying(row, 10)), 4)
        for parts in ([], [part(bone=None)], [part(rotation=[])], [part(position=None)]):
            with self.assertRaises(Missing):
                bodies.lying(dict(rest=rest, copy=dict(dead=True, parts=parts)), 10)

    def test_a_wedged_body_that_never_sleeps_rests_once_it_lies_still(self):
        # Awake for 30 s, its bones within 2 units, the same on both games.
        def rests(path):
            history = []
            for i, x in enumerate(path):
                parts = [part(awake=True, position=[x, 0, 0])]
                still = bodies.lay_still(history, i * 0.5, parts)
            return not bodies.ragdoll_rest(dict(dead=True, parts=parts, still=still), {2})
        self.assertTrue(rests([i % 3 for i in range(12)]))
        self.assertFalse(rests([i % 3 for i in range(8)]))
        self.assertFalse(rests([i for i in range(12)]))

    def test_timeout_uses_the_same_driver_and_bones_without_another_rpc(self):
        ctx = offline(1)
        ctx.resolve.side_effect = [1, 2]
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, bodies=[part()], driver=dict(powered=True)),
                                                  dict(ok=True, bodies=[part(40)], driver=dict(powered=False))]
        with self.assertRaisesRegex(Failed, "bone 0"):
            actions.PhysicsActions.ragdoll_lies_as_owner(ctx, "", 1, "client", 2)
        event = ctx.observe.call_args.kwargs
        self.assertTrue(event["row"]["rest"]["driver"]["powered"])
        self.assertFalse(event["row"]["copy"]["driver"]["powered"])
        self.assertEqual(event["differences"], bodies.lying(event["row"], actions.BONE_APART))
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)

    @staticmethod
    def lies_after(owner, copy):
        """What each game's ragdoll reads in turn, the owner's first rest first. One copy a poll."""
        ctx = offline(1)
        ctx.resolve.side_effect = [1, 2]
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        reads = {1: iter(owner), 2: iter(copy)}
        ctx.game.return_value.rpc.side_effect = lambda request: dict(ok=True, bodies=next(reads[request["actor"]]))

        def wait(label, predicate, seconds, *, explain):
            if not any(predicate() for _ in range(len(copy) if "lies as" in label else 1)):
                raise TestFailure(f"{label}: {explain()}")

        ctx.wait_for = wait
        actions.PhysicsActions.ragdoll_lies_as_owner(ctx, "", 1, "client", 2)

    def test_the_copy_follows_an_owner_moved_after_its_first_rest(self):
        # The drag's owner: moved again once at rest.
        self.lies_after([[part()], [part(40)]], [[part(20)], [part(40)]])

    def test_a_copy_that_reaches_only_the_owners_first_rest_fails(self):
        with self.assertRaisesRegex(TestFailure, "bone 0"):
            self.lies_after([[part()], [part(40)]], [[part(20)], [part()]])

    def test_an_owner_awake_or_without_its_whole_simulated_ragdoll_proves_nothing(self):
        for now, copy, expected in (([part(awake=True)], [part()], "owner body 0 awake"),
                                    ([part(motion=4)], [part()], "no simulated body"),
                                    ([part(), part()], [part(), part()], "owner bones")):
            with self.subTest(expected), self.assertRaisesRegex(TestFailure, expected):
                self.lies_after([[part()], now], [[part(40)], copy])
        with self.assertRaises(Inconclusive):
            self.lies_after([[part()], []], [[part(40)], []])

    def test_knockdown_needs_a_real_delayed_pose_and_one_state_per_actor_per_poll(self):
        for delay in (0.05, 0.6):
            with self.assertRaises(Missing):
                bodies.knockdown_pose(dict(owner=[part()], copy=[part()], age=delay))
        for parts, expected in (([part(4)], None), ([part(5)], Failed), ([], Inconclusive)):
            ctx = offline(1)
            ctx.actor_snapshot.side_effect = [dict(state=dict(knock=k)) for k in (1, 1, 1, 1, 0, 0)]
            ctx.ragdoll_of.side_effect = [[part()], parts, [part()], parts]
            ctx.wait_for = polls()
            with patch.object(actions.time, "monotonic", side_effect=[0, 0.12, 1.1]):
                if expected:
                    with self.assertRaises(expected) as failure:
                        actions.follow_fall(ctx, "", 1, "client", 2)
                    self.assertIs(type(failure.exception), expected)
                else:
                    actions.follow_fall(ctx, "", 1, "client", 2)
                    self.assertEqual(ctx.actor_snapshot.call_count, 4)

    def test_every_killer_and_body_is_followed_and_lydia_goes_down_three_times(self):
        ctx = offline(1)
        rows, killers = [], []

        def wounded(kind):
            def stage(ctx, killer):
                killers.append((killer, kind))
                body = MagicMock()
                body.__enter__.return_value = rows.append(Mock(recorded=MagicMock())) or rows[-1]
                body.__exit__.return_value = False
                return body
            return stage

        kinds = ("wolf", "bandit", "other_player")
        with (patch.multiple(ragdoll_lies_as_host, **{k: wounded(k) for k in kinds}),
              patch.object(ragdoll_lies_as_host, "lydia") as lydia):
            ragdoll_lies_as_host.run(ctx)
        self.assertEqual(killers, [(who, kind) for who in ("host", "guest") for kind in kinds])
        for body in rows:
            for step in (body.struck_down, body.expect_dead_on_both_games, body.expect_lies_the_same,
                         body.expect_fell_the_same):
                step.assert_called_once_with()
        npc = lydia.return_value.__enter__.return_value
        self.assertEqual([c.args[0] for c in npc.turn_to_host.call_args_list], ["front", "back", "front"])
        self.assertEqual(npc.expect_fell_and_rose_the_same.call_count, 3)

    def hillside(self, **changes):
        """The hillside round with Ralof beside the line of fire: who was where at each of the two shots, and the game."""
        ctx, places, shots = offline(1), {7: [10, 130, 0], 8: [40, -60, 0]}, []
        ctx.my_position.return_value, ctx.scene_spot.return_value = [0, 0, 0], [0, 450, 0]
        ctx.nearby_shared.return_value = [dict(host=7), dict(host=8)]
        ctx.floor_beneath.return_value = -300
        ctx.stage_host_npc.side_effect = places.__setitem__
        ctx.configure_mock(**changes)

        def body(ctx, killer):
            shots.append((killer, dict(places), ctx.freeze.call_count))
            return MagicMock()

        with patch.object(ragdoll_lies_as_host, "bandit_on_slope", body), \
                patch.object(ragdoll_lies_as_host, "dies_the_same"):
            ragdoll_lies_as_host.hillside(ctx)
        return ctx, shots

    def test_the_saves_companions_stand_out_of_both_fireballs_and_are_let_go(self):
        ctx, shots = self.hillside()
        self.assertEqual([killer for killer, *_ in shots], ["host", "guest"])
        for killer, places, let_go in shots:
            self.assertEqual(let_go, 0)
            for npc, at in places.items():
                with self.subTest(killer=killer, npc=npc):
                    self.assertGreater(math.dist(at[:2], [0, 450]), ragdolls.BLAST_GAP + 320)  # Fireball's reach
                    self.assertLess(at[1], -320)  # behind the host, who stands between them and the bandit
        self.assertEqual(ctx.freeze.call_args_list, [call("", 7, False), call("", 8, False)])

    def test_companions_without_a_place_to_stand_are_let_go_before_any_shot(self):
        with self.assertRaisesRegex(Inconclusive, "no floor"):
            self.hillside(**{"floor_beneath.return_value": None})

    def test_a_fallen_player_is_struck_once_and_gets_up_before_the_next_body(self):
        for killer, survivor, owner in (("host", "", "client"), ("guest", "client", "")):
            ctx = offline(1)
            ctx.other_player.return_value = 9
            with (patch.object(ragdolls.play, "wound_player") as wound, patch.object(ragdolls.play, "copy_near_death"),
                  patch.object(ragdolls.play, "wait_down") as up,
                  patch.object(ragdolls.play, "party_held_in_combat") as fight):
                with ragdolls.other_player(ctx, killer) as victim:
                    victim.trace = Mock()
                    self.assertEqual(victim.pair, (owner, 0x14, survivor, 9))
                    victim.struck_down()
                    up.assert_not_called()
            fight.assert_called_once_with(ctx, survivor)
            wound.assert_called_once_with(ctx, owner)
            ctx.cast_spell.assert_called_once_with(survivor, 9, FIREBOLT)
            up.assert_called_once()

    def test_long_waits_drain_the_trace_and_a_dropped_frame_is_a_gap(self):
        for dropped in (0, 5):
            ctx = offline(1)
            ctx.game.return_value.rpc.side_effect = lambda request, **kw: dict(
                ok=True, entries=[], dropped=0 if "refs" in request or request.get("stop") else dropped)
            body = ragdolls.Body(ctx, "host kills wolf", {"": 1, "client": 2}, owner="")
            body.killer, body.spell = "", 3
            with (tempfile.TemporaryDirectory() as folder, patch.object(actions, "TRACES", Path(folder)),
                  patch.object(ragdolls.play, "actor_dead")):
                with self.assertRaisesRegex(Inconclusive, "dropped 5") if dropped else contextlib.nullcontext():
                    with body.recorded():
                        body.struck_down()
                        body.expect_dead_on_both_games()
                        body.expect_lies_the_same()
            drains = [c for c in ctx.game.return_value.rpc.call_args_list if c.args[0] == {"cmd": "body_trace"}]
            self.assertEqual(len(drains), 4)
            ctx.ragdoll_lies_as_owner.assert_called_once_with("", 1, "client", 2, trace=body.trace)

    def test_a_replaced_copy_or_missing_frames_cannot_pass_as_one_fall(self):
        def frames(actor, **changes):
            return [dict(dict(t=t, id=actor, flags_3d=0, knock=0, position=[0, 0, 0], bodies=[part()],
                              registration=4), **(changes if t == 3 else {})) for t in (1, 2, 3)]

        def judge(copy):
            ctx = offline(1)
            body = ragdolls.Body(ctx, "host kills wolf", {"": 1, "client": 2}, owner="")
            body.trace = Mock(samples={"": frames(1), "client": copy}, folder="trace")
            body.trace.report.return_value, body.trace.beyond_owner.return_value = "", None
            body.expect_fell_the_same()

        judge(frames(2))
        with self.assertRaisesRegex(Failed, "copy changed registration") as failure:
            judge(frames(2, registration=5))
        self.assertNotIsInstance(failure.exception, Inconclusive)
        for gap in ([], frames(2)[:2], frames(2, bodies=None)):
            with self.assertRaises(Inconclusive):
                judge(gap)

    def test_skeleton_comparison_retains_spin_timing_jitter_and_snaps_together(self):
        def frame(time, x):
            return dict(t=time, flags_3d=0, knock=5, bodies=[part(x)])

        frames = [dict(frame(t, x), id=1, position=[x, 0, 0]) for t, x in [(0, 0), (50000, 20)]]
        with self.assertRaises(Missing):
            bodies.fall_frames([dict(frames[0], bodies=None)], 1)
        measures = bodies.skeleton(bodies.fall_frames(frames, 1), [frame(200000, 45)], [100000, 360000])
        view = dict(frames=4, bodies=2)
        row = dict(owner=view, copy=view, motion=dict(spins=[], getups=[(1, 1.25)]), snaps=[], **measures)
        self.assertEqual(bodies.trace_problems(row, getup=0.25, stray=25), [])
        with self.assertRaises(Missing):
            bodies.trace_problems(dict(row, compared=0), getup=0.25, stray=25)
        up = bodies.fall_frames([dict(frame(200000 + n * 16000, 45), id=1, position=[0, 0, 0],
                                      flags_3d=(1 << 20) if n else 0) for n in range(3)], 1)
        with self.assertRaisesRegex(Missing, "out of view"):
            bodies.trace_problems(dict(row, **bodies.skeleton(frames, up, [100000, 360000])), getup=0.25, stray=25)
        row.update(jitter="shake", worst=26, snaps=[dict(jump=14)],
                   motion=dict(spins=[dict(start=0.1, worst=31)], getups=[(1, None)]))
        self.assertEqual(len(bodies.trace_problems(row, getup=0.25, stray=25)), 5)
        with self.assertRaises(Missing):
            bodies.trace_problems(dict(owner=view, copy=dict(frames=5, bodies=0)))


class SharedWorld(unittest.TestCase):
    def test_known_fields_and_a_transient_difference_leave_only_the_persistent_one(self):
        ctx = offline(1)
        quick = {"1": dict(hidden="yes", base="a"), "2": dict(lock="closed")}
        self.readings(ctx, [(quick, {}), (quick, {}), ({"1": dict(hidden="no", base="b"), "2": dict(items="late")}, {})])
        with patch.object(actions.time, "monotonic", side_effect=[1, 2, 5]):
            result = actions.PhysicsActions.check_world(ctx, {("1", "hidden")})
        self.assertEqual(result, {"1": dict(base="b")})
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["persistent"], result)
        self.readings(ctx, [({}, {})])
        self.assertEqual(actions.PhysicsActions.check_world(ctx), {})

    def test_world_diff_compares_only_the_cells_both_games_have_loaded(self):
        ctx = offline(1)
        near = dict(id=0x20, base=0x30, cell=1, type=34, flags=0, position=[0, 0, 0], has_3d=True)
        far = dict(near, id=0x21, cell=2)  # around the host's player only
        ctx.sample_worlds.return_value = ({0x20: near, 0x21: far}, {0x20: dict(near)}, [], [])
        ctx.game.return_value.read_status.return_value = {}
        ctx.shared_world_rows = lambda: actions.PhysicsActions.shared_world_rows(ctx)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            Commands.command_world_diff(ctx, Mock(details=0))
            ctx.shared_world_rows = lambda: [Row("chest", {}, loosened=["closed chest, other items"])]
            Commands.command_world_diff(ctx, Mock(details=0))
        self.assertEqual(output.getvalue().count("in sync"), 2)
        self.assertIn("1 compared loosely: chest closed chest, other items", output.getvalue())

    def look(self, *, guest, away=("client",), world=None, rows=None):
        """look_again with the host's plate up. `guest(beside)`: how high the guest's is drawn, by where its player is."""
        ctx = offline(1)
        beside = {game: game not in away for game in ("", "client")}
        row = lambda z, **extra: dict(id=0xFDA6B, base=0x1A4BB, type=24, flags=0, changes=0x800000, position=[0, 0, 266],
                                      pose={"Plate": dict(position=[0, 0, z], rotate=[1, 0, 0, 0, 1, 0, 0, 0, 1])}, **extra)
        ctx.world_state.side_effect = lambda game, refs: {
            ref: {**row(guest(beside["client"]) if game else 266, **(rows or {})), "id": ref} for ref in refs}
        ctx.my_position.side_effect = lambda game: [0, 0, 266] if beside[game] else [4000, 0, 266]
        ctx.put_player.side_effect = lambda game, at, gap: beside.update({game: True})
        world = world or {"FDA6B (ACTI 1A4BB)": dict(pose="Plate at 266 vs 263")}
        with patch.object(actions.time, "sleep"):
            return ctx, world, actions.PhysicsActions.look_again(ctx, world, seconds=0.05)

    def test_an_object_drawn_apart_out_of_sight_is_read_again_beside_the_player(self):
        ctx, _, left = self.look(guest=lambda beside: 266 if beside else 263)
        self.assertEqual(left, {})
        ctx.put_player.assert_called_once_with("client", "FDA6B", 150.0)  # only the game whose player was far

    def test_an_object_still_drawn_apart_beside_the_player_fails_by_name(self):
        _, _, left = self.look(guest=lambda beside: 263)
        self.assertEqual(set(left), {"FDA6B (ACTI 1A4BB)"})
        # In a player's sight from the start: nothing to look at again.
        ctx, world, left = self.look(guest=lambda beside: 263, away=())
        self.assertEqual(left, world)
        ctx.put_player.assert_not_called()

    def test_a_trap_hanging_still_beside_the_player_is_not_excused_by_the_other_games_swing(self):
        ctx, world, _ = self.look(guest=lambda beside: 263)
        swing = itertools.cycle((256, 263, 263, 270, 277, 270))  # past the still one, and two readings long
        host = lambda: dict(ctx.world_state("client", [0xFDA6B])[0xFDA6B])
        read = ctx.world_state.side_effect
        ctx.world_state.side_effect = lambda game, refs: read(game, refs) if game else {
            0xFDA6B: {**host(), "pose": {"Plate": dict(position=[0, 0, next(swing)], rotate=[1, 0, 0, 0, 1, 0, 0, 0, 1])}}}
        ctx.my_position.side_effect = lambda game: [4000, 0, 266]
        with patch.object(actions.time, "sleep"):
            self.assertEqual(set(actions.PhysicsActions.look_again(ctx, world, seconds=0.05)), set(world))

    def test_only_a_few_objects_drawn_apart_and_nothing_else_are_looked_at_again(self):
        pose = dict(pose="apart")
        plates = {f"{0xFDA00 + n:X} (ACTI 1A4BB)": pose for n in range(6)}
        body = dict(collision=[dict(node="Plate", in_world=True, motion=3, awake=False, position=[0, 0, 0], rotation=[0, 0, 0, 1])])
        for world, rows in ((plates, None), ({"FDA6B (ACTI 1A4BB)": dict(pose="apart", changes="- vs 0x800000")}, None),
                            ({"FDA6B (ACTI 1A4BB)": pose, "20 (DOOR 30)": dict(lock="closed")}, None),
                            ({"created ACTI 1A4BB at (0, 0, 0) (FF000801 on host)": pose}, None),
                            ({"FDA6B (ACTI 1A4BB)": pose}, body)):
            with self.subTest(world=world):
                ctx, world, left = self.look(guest=lambda beside: 266 if beside else 263, world=world, rows=rows)
                self.assertEqual(left, world)
                ctx.put_player.assert_not_called()

    def readings(self, ctx, rows, far=()):
        """Each reading: (differences, {ref: (host awake, guest awake)}[, {ref: why it was compared loosely}])."""
        def read(idle_samples=None):
            differences, state, *loose = rows.pop(0)
            return [Row(ref, fields, state.get(ref, (False, False)), far_apart=ref in far) for ref, fields in differences.items()] + [
                Row(ref, {}, loosened=reasons) for ref, reasons in (loose[0] if loose else {}).items()]
        ctx.shared_world_rows.side_effect = read

    def test_a_falling_body_is_compared_once_it_sleeps_in_both_games(self):
        ctx = offline(1)
        fall = {"corpse": dict(collision="turned", pose="bent")}
        self.readings(ctx, [(fall, {"corpse": (True, True)}), (fall, {"corpse": (True, True)}),
                            (fall, {"corpse": (True, True)}), ({}, {})])
        with patch.object(actions.time, "monotonic", side_effect=[0, 2, 5, 9]):
            self.assertEqual(actions.PhysicsActions.check_world(ctx), {})
        # Asleep in both and still apart: compared as any other difference, over its own window.
        rest = {"corpse": dict(collision="turned")}
        self.readings(ctx, [(fall, {"corpse": (True, False)}), (rest, {"corpse": (False, False)}),
                            (rest, {"corpse": (False, False)}), (rest, {"corpse": (False, False)})])
        with patch.object(actions.time, "monotonic", side_effect=[0, 2, 4, 6]):
            self.assertEqual(actions.PhysicsActions.check_world(ctx), {"corpse": dict(collision="turned")})

    def test_a_moving_bodys_place_waits_for_its_rest_as_its_pose_does(self):
        slide = {"corpse": dict(position="0 vs 8", position_3d="0 vs 8", collision="apart")}
        for state, moving, expected in (
                ((True, True), True, None), ((False, True), True, "awake on the guest only"),
                ((True, True), False, "awake in both games"), ((False, False), True, "^0 vs 8$")):
            with self.subTest(state=state, host_moving=moving):
                ctx = offline(1)
                self.readings(ctx, [(slide, {"corpse": state})] * 3)
                with patch.object(actions.time, "monotonic", side_effect=[0, 8, 16]):
                    result = actions.PhysicsActions.check_world(ctx, host_moving=moving)
                if expected is None:
                    self.assertEqual(result, {})
                else:
                    self.assertRegex(result["corpse"]["position"], expected)

    def test_a_copy_far_from_its_moving_corpse_fails_in_a_moving_scene_too(self):
        def corpse(x):
            return dict(id=0x1019F2, base=1, cell=1, type=29, flags=0, position=[0, 0, 0], position_3d=[x, 0, 0])
        for gap, far in ((49, False), (51, True)):
            with self.subTest(gap=gap):
                [row] = world_rows({0x1019F2: corpse(0)}, {0x1019F2: corpse(gap)})
                self.assertEqual(row.far_apart, far)
        ctx = offline(1)
        self.readings(ctx, [({"corpse": dict(position_3d="0 vs 72")}, {"corpse": (True, True)})] * 2, far=("corpse",))
        with patch.object(actions.time, "monotonic", side_effect=[0, 16]):
            result = actions.PhysicsActions.check_world(ctx, host_moving=True)
        self.assertRegex(result["corpse"]["position_3d"], "still moving after 15 s .awake in both games.: 0 vs 72")

    def test_a_body_both_games_keep_rolling_in_one_place_may_differ_by_its_turn_alone(self):
        def egg(x, turn, awake=True, node=0):
            return dict(id=0x107775, base=0x23D77, cell=1, type=30, flags=0, position=[x, 0, 4], position_3d=[x, 0, 4], changes=1,
                        pose={"BirdEgg03:0": dict(position=[x + node, 0, 4], rotate=[1, 0, 0, 0, 1, 0, 0, 0, 1])},
                        collision=[dict(node="BirdEgg03", in_world=True, motion=3, awake=awake, position=[x, 0, 4],
                                        rotation=[0, 0, *turn])])
        turned = [math.sin(0.5), math.cos(0.5)]
        for guest, passes in ((egg(1.4, turned, node=3), True), (egg(3, turned), False), (egg(0, turned, awake=False), False)):
            with self.subTest(guest=guest):
                ctx = offline(1)
                ctx.shared_world_rows.side_effect = lambda **_: world_rows({0x107775: egg(0, [0, 1])}, {0x107775: guest})
                ctx.my_position.return_value = [0, 0, 0]
                with patch.object(actions.time, "monotonic", side_effect=[0, 8, 16]):
                    result = actions.PhysicsActions.check_world(ctx, notes=(notes := []))
                self.assertEqual(not result, passes)
                self.assertEqual(any("1 only turned apart, still moving in both games: 107775" in note for note in notes), passes)

    def test_a_loose_item_rolling_on_the_host_with_no_player_near_may_lie_elsewhere(self):
        # The hillside's kettle: its motion is sent to no player 11,000 units away, its rest to everyone.
        def kettle(x, awake=True):
            return dict(id=0x97821, base=0x12FE6, cell=1, type=32, flags=0, position=[x, 0, 0], position_3d=[x, 0, 0], changes=1,
                        collision=[dict(node="Kettle", in_world=True, motion=2, awake=awake, position=[x, 0, 0], rotation=[0, 0, 0, 1])])
        rolling, stands = kettle(0), kettle(1500)
        for host, guest, players, passes in (
                (rolling, stands, (-11000, -11200), True), (rolling, stands, (-2000, -11200), False),
                (rolling, stands, (5000, 5400), True),  # near it only as the guest has it
                (kettle(0, awake=False), stands, (-11000, -11200), False),
                (kettle(0, awake=False), kettle(1500, awake=False), (-11000, -11200), False)):
            with self.subTest(host=host, guest=guest, players=players):
                ctx = offline(1)
                ctx.shared_world_rows.side_effect = lambda **_: world_rows({0x97821: host}, {0x97821: guest})
                ctx.my_position.side_effect = lambda game: [players[1 if game else 0], 0, 0]
                with patch.object(actions.time, "monotonic", side_effect=[0, 8, 16]):
                    result = actions.PhysicsActions.check_world(ctx, notes=(notes := []))
                self.assertEqual(not result, passes)
                self.assertEqual(any("1 not compared, still moving on the host with no player near: 97821" in note for note in notes),
                                 passes)

    def test_only_the_moving_references_body_rows_wait(self):
        ctx = offline(1)
        first = {"corpse": dict(collision="turned", flags="1 vs 2"), "door": dict(lock="closed")}
        later = {"corpse": dict(collision="turned", flags="1 vs 2"), "door": dict(lock="closed"), "cart": dict(flags="new")}
        self.readings(ctx, [(first, {"corpse": (True, True)}), (later, {"corpse": (True, True)}),
                            (later, {"corpse": (True, True)})])
        with patch.object(actions.time, "monotonic", side_effect=[0, 2, 16]):
            result = actions.PhysicsActions.check_world(ctx)
        self.assertEqual(result["door"], dict(lock="closed"))
        self.assertEqual(result["corpse"]["flags"], "1 vs 2")
        self.assertNotIn("cart", result)  # appeared after the first reading, as before
        # A world where nothing is awake takes the plain window: two readings, as before.
        self.readings(ctx, [({"door": dict(lock="closed")}, {}), ({"door": dict(lock="closed")}, {})])
        with patch.object(actions.time, "monotonic", side_effect=[0, 4]):
            self.assertEqual(actions.PhysicsActions.check_world(ctx), {"door": dict(lock="closed")})

    def test_a_body_still_awake_at_the_deadline_fails_naming_the_awake_game(self):
        ctx = offline(1)
        fall = {"corpse": dict(collision="turned"), "pot": dict(collision="apart")}
        state = {"corpse": (True, True), "pot": (True, False)}
        state = dict(state, bucket=(True, True))
        fall = dict(fall, bucket=dict(pose="tipped"))
        self.readings(ctx, [(fall, state), (fall, state), (fall, dict(state, corpse=(False, True)))])
        with patch.object(actions.time, "monotonic", side_effect=[0, 8, 16]):
            result = actions.PhysicsActions.check_world(ctx)
        self.assertRegex(result["corpse"]["collision"], r"^still moving after 15 s \(awake on the guest\): turned$")
        self.assertRegex(result["pot"]["collision"],
                         r"^still moving after 15 s \(awake on the host only, asleep on the guest, all the wait\): apart$")
        self.assertEqual(result["bucket"]["pose"], "still moving after 15 s (awake in both games): tipped")

    def test_all_the_wait_is_said_only_of_a_body_apart_since_the_first_reading(self):
        ctx = offline(1)
        apart, awake = dict(collision="apart"), {"pot": (False, True), "cup": (False, True)}
        self.readings(ctx, [({"pot": apart}, awake), ({"pot": apart}, awake), ({"pot": apart, "cup": apart}, awake)])
        with patch.object(actions.time, "monotonic", side_effect=[0, 8, 16]):
            result = actions.PhysicsActions.check_world(ctx)
        self.assertIn("(awake on the guest only, asleep on the host, all the wait)", result["pot"]["collision"])
        self.assertEqual(result["cup"]["collision"], "still moving after 15 s (awake on the guest): apart")

    def test_a_scene_skyrim_keeps_moving_notes_what_is_still_awake_on_the_host(self):
        fall = {"corpse": dict(collision="turned", flags="1 vs 2"), "pot": dict(collision="apart"),
                "bucket": dict(pose="tipped"), "cup": dict(collision="moved")}
        state = {"corpse": (True, True), "pot": (False, True), "bucket": (True, False)}
        ctx = offline(1)
        self.readings(ctx, [(fall, dict(state, cup=(True, True))), (fall, state), (fall, state)])
        with patch.object(actions.time, "monotonic", side_effect=[0, 8, 16]):
            result = actions.PhysicsActions.check_world(ctx, host_moving=True, notes=(notes := []))
        self.assertEqual(notes, ["2 not compared, still moving on the host: bucket, corpse"])
        self.assertEqual(result["corpse"], dict(flags="1 vs 2"))  # what has nothing to do with its motion still counts
        self.assertNotIn("bucket", result)
        self.assertRegex(result["pot"]["collision"], r"^still moving after 15 s \(awake on the guest only")
        self.assertEqual(result["cup"], dict(collision="moved"))  # asleep in both and apart

    def test_the_last_reading_names_what_it_compared_loosely(self):
        # An unmoved body (world_state's 'moved' False on both games) passes within UNMOVED_TOLERANCE: counted, not hidden.
        ctx = offline(1)
        door = {"door": dict(lock="closed")}
        self.readings(ctx, [(door, {}, {"C9FE7": ["unmoved"], "CA00F": ["both asleep"]}), (door, {}, {"C9FE7": ["unmoved"]})])
        with patch.object(actions.time, "monotonic", side_effect=[0, 4]):
            self.assertEqual(actions.PhysicsActions.check_world(ctx, notes=(notes := [])), door)
        self.assertEqual(notes, ["1 compared loosely: C9FE7 unmoved"])
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["loosened"], ["C9FE7 unmoved"])

    def test_a_door_opening_is_compared_once_it_rests_on_both_games(self):
        # faendal-letter, copies_follow_owners_graphs_in_town: an NPC's door read mid-swing (open state 2 vs 3).
        def door(state, changes=None):
            return dict(id=0x13423, base=0x29CB0, cell=1, type=29, flags=0, position=[0, 0, 0], open_state=state,
                        changes=changes)
        [row] = world_rows({0x13423: door(2, 0x800000)}, {0x13423: door(3)})
        self.assertEqual((row.awake, set(row.fields)), ((True, False), {"open_state", "changes"}))
        ctx = offline(1)
        swing = {"door": dict(open_state="2 vs 3", changes="0x800000 vs -")}
        self.readings(ctx, [(swing, {"door": (True, False)}), (swing, {"door": (True, False)}), ({}, {})])
        with patch.object(actions.time, "monotonic", side_effect=[0, 2, 5]):
            self.assertEqual(actions.PhysicsActions.check_world(ctx), {})
        # At rest and still apart (the guest's stays closed): a difference, reported.
        rest = {"door": dict(open_state="1 vs 3")}
        self.readings(ctx, [(swing, {"door": (True, False)}), (rest, {}), (rest, {}), (rest, {})])
        with patch.object(actions.time, "monotonic", side_effect=[0, 2, 4, 6]):
            self.assertEqual(actions.PhysicsActions.check_world(ctx), {"door": dict(open_state="1 vs 3")})
        # Still opening at the deadline: fails by name.
        self.readings(ctx, [(swing, {"door": (True, False)})] * 3)
        with patch.object(actions.time, "monotonic", side_effect=[0, 8, 16]):
            result = actions.PhysicsActions.check_world(ctx)
        self.assertRegex(result["door"]["open_state"], r"^still moving after 15 s \(awake on the host only")

    def test_world_differences_reports_which_game_has_the_reference_awake(self):
        def ref(awake, x):
            return dict(id=0x1019A9, base=0xEBE06, cell=1, type=28, flags=0, position=[0, 0, 0],
                        collision=[dict(node="Bone01", in_world=True, motion=3, awake=awake, position=[x, 0, 0],
                                        rotation=[0, 0, 0, 1])])
        [row] = world_rows({0x1019A9: ref(True, 0)}, {0x1019A9: ref(False, 40)})
        self.assertEqual((row.awake, set(row.fields)), ((True, False), {"collision"}))

    def test_collision_reports_membership_in_both_games_even_when_only_the_positions_differ(self):
        host = part(5095, node="RopeL06", in_world=True)
        guest = part(5109, node="RopeL06", in_world=True)
        self.assertIn("in world at (5095, 0, 0) vs in world at (5109, 0, 0)", collision_difference([host], [guest]))
        guest["in_world"] = False
        self.assertIn("vs out of world at", collision_difference([host], [guest]))
        self.assertIn("in world vs out of world", collision_difference([host], [guest], places=False))

    def compare_wall(self, *, lookup=True, reverse=False, kind=34, **changes):
        # Two solo games. After loading the other game's plain save the wall was drawn
        # in exactly the same place, but its parent was an unattached exterior cell at grid (0, 0).
        wall = dict(id=0x89F60, base=0x89FE9, cell=0x1A27F, type=kind, flags=0, position=[10, 20, 30],
                    rotation=[0, 0, 0], scale=1, has_3d=True, hidden=False, position_3d=[10, 20, 30])
        other = dict(wall, id=7)
        worlds = [{7: other, wall["id"]: wall}, {7: other}]
        if reverse:
            worlds.reverse()
        found = dict(wall, attached=False, cell=0xFF000A70, parent=dict(interior=False, grid=[0, 0]))
        found.update(changes)
        ctx = offline(1)
        ctx.sample_worlds.return_value = (*worlds, [], [])
        ctx.game.return_value.read_status.return_value = {}
        rpc = ctx.game.return_value.rpc
        rpc.return_value = dict(ok=True, references=[found] if lookup else [])
        ctx.world_state.side_effect = lambda *a, **kw: actions.PhysicsActions.world_state(ctx, *a, **kw)
        result = differing(actions.PhysicsActions.shared_world_rows(ctx))
        return result, ctx

    def test_a_drawn_wall_under_the_persistent_cell_is_compared_by_id_on_either_game(self):
        for reverse in (False, True):
            with self.subTest(reverse=reverse):
                result, ctx = self.compare_wall(reverse=reverse)
                self.assertEqual(result, {})
                ctx.world_state.assert_called_once_with("" if reverse else "client", [0x89F60], anywhere=True)
                request = ctx.game.return_value.rpc.call_args.args[0]
                self.assertTrue(request["details"] and request["anywhere"])
                self.assertEqual(request["ids"], [0x89F60])

    def test_statics_listed_in_different_attached_cells_still_differ(self):
        wall = dict(id=0x89F60, base=0x89FE9, cell=0x1A27F, type=34, flags=0, position=[0, 0, 0], has_3d=True)
        result = actions.world_differences({wall["id"]: wall}, {wall["id"]: dict(wall, cell=0x1A274)})
        self.assertEqual(result, {"89F60 (STAT 89FE9)": {"cell": "1A27F vs 1A274"}})

    def test_only_the_unattached_walls_encounter_zone_record_follows_the_parent(self):
        for reverse in (False, True):
            result, _ = self.compare_wall(reverse=reverse, changes=0x20000000)
            self.assertEqual(result, {})
        for change in (dict(changes=0x20000010), dict(changes=0x20000000, hidden=True),
                       dict(changes=0x20000000, position_3d=[14, 20, 30])):
            with self.subTest(change=change):
                result, _ = self.compare_wall(**change)
                self.assertIn("89F60 (STAT 89FE9)", result)

    def test_the_same_wall_must_still_be_visible_in_place_and_have_its_collision(self):
        for field, value in (("base", 22), ("hidden", True), ("position_3d", [20, 20, 30]),
                             ("collision", [dict(node="wall", motion=5, position=[1, 2, 3], rotation=[0, 0, 0, 1],
                                                 awake=False, in_world=True)])):
            with self.subTest(field=field):
                result, _ = self.compare_wall(**{field: value})
                self.assertIn(field, result["89F60 (STAT 89FE9)"])

    def test_an_unloaded_wall_or_a_different_reference_is_still_missing(self):
        for change in (dict(lookup=False), dict(id=9), dict(has_3d=False), dict(attached=True),
                       dict(cell=0x1A274), dict(parent=dict(interior=True, grid=[0, 0])),
                       dict(parent=dict(interior=False, grid=[3, 4])), dict(type=29)):
            with self.subTest(change=change):
                result, _ = self.compare_wall(**change)
                self.assertEqual(result, {"89F60 (STAT 89FE9)": {"present": "host only"}})
        result, ctx = self.compare_wall(kind=29)
        self.assertTrue(result)
        ctx.world_state.assert_not_called()

    def test_an_empty_world_is_not_agreement_but_an_absent_requested_object_is_readable(self):
        ctx = offline(1)
        ctx.game.return_value.rpc.return_value = dict(ok=True, references=[])
        with self.assertRaises(Inconclusive):
            actions.PhysicsActions.world_state(ctx, "")
        self.assertEqual(actions.PhysicsActions.world_state(ctx, "", [10]), {})
        ctx.sample_worlds.return_value = ({1: dict(cell=1)}, {2: dict(cell=2)}, [], [])
        with self.assertRaises(Inconclusive):
            actions.PhysicsActions.shared_world_rows(ctx)

    def test_event_timeout_keeps_order_and_both_sides_without_rereading(self):
        ctx = offline(1)
        ctx.object_events.side_effect = [["open", "close"], ["close", "open"]]
        differences = actions.change_events(ctx, {"": 2, "client": 3}, 12, "open")
        self.assertIn("events", differences)
        self.assertEqual(ctx.object_events.call_count, 2)
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["guest"], ["close", "open"])
        ctx.object_events.side_effect = [GameCrash("lost")]
        with self.assertRaises(GameCrash):
            actions.change_events(ctx, {"": 2, "client": 3}, 12, "open")

    def test_change_requires_the_target_field_even_if_the_world_has_moved(self):
        before = dict(flags=0, position=[0, 0, 0])
        moved = dict(before, position=[0, 0, 64])
        self.assertFalse(actions.host_change("move", before, moved))
        self.assertIn("test", actions.host_change("disable", before, moved))
        self.assertFalse(actions.host_change("disable", before, dict(moved, flags=actions.FORM_DISABLED)))

    def test_gold_added_to_a_full_closed_chest_is_a_change_and_left_gold_is_not_restored(self):
        # Closed chests compare only empty or not.
        chest = dict(type=28, id=0x10DA00, flags=0, items={f"{0x1AFBF + i:X}": 1 for i in range(90)})
        richer = dict(chest, items={**chest["items"], "F": 7})
        self.assertEqual(actions.host_change("add items", chest, richer), {})
        self.assertIn("items", actions.restored_fields(chest, richer))

    def test_host_undo_with_a_stale_count_is_not_issued_twice(self):
        ctx = offline(1)
        ctx.world_state.return_value = {10: dict(items={"F": 14})}
        ctx.guest_matches.return_value = {}
        fields = {}
        actions.undo_change(ctx, 10, dict(items={"F": 7}), ["{r}.removeitem F 7"], dict(r="A"), fields)
        self.assertIn("restore host", fields)
        ctx.console_on.assert_called_once_with("", "A.removeitem F 7")
        ctx.world_state.assert_called_once_with("", [10])

    def test_bad_setup_is_inconclusive_and_a_real_difference_takes_priority(self):
        self.assertCountEqual(world_changes_reach_guest.CHANGES, [row[0] for row in WORLD_CHANGES])
        for fields, verdict in (({}, None), (dict(stage="blocked"), Inconclusive),
                                (dict(gap="missing", lock="bad"), Failed)):
            ctx = offline(1)
            ctx.world_state.return_value = {1: dict(base=2)}
            ctx.sample_worlds.return_value = ({1: dict(id=1)}, {1: dict(id=1)}, [], [])
            ctx.world_change_reaches_guest.return_value = fields
            ctx.pick_reference.return_value = 1
            ctx.created_reaches_guest.return_value = {}
            with patch.object(world_changes, "compare_worlds", return_value=[]) as compared, \
                    patch.object(world_changes.SharedWorld, "guest_views", lambda *_: contextlib.nullcontext(lambda _: {})):
                if verdict:
                    with self.assertRaises(verdict) as failure:
                        world_changes_reach_guest.run(ctx)
                    self.assertIs(type(failure.exception), verdict)
                else:
                    world_changes_reach_guest.run(ctx)
            self.assertEqual(compared.call_count, 2)
            self.assertEqual(ctx.world_change_reaches_guest.call_count, len(WORLD_CHANGES))
            ctx.created_reaches_guest.assert_called_once()

    def test_the_guest_watches_the_coins_come_and_go_in_the_open_list(self):
        # Contents reach a guest only while it views the container
        # (HostHolders::Refresh), so the host's 7 coins never reached the closed dresser C2CE4 on the guest.
        def run(lists):
            ctx = offline(1)
            ctx.world_state.return_value, ctx.pick_reference.return_value = {10: dict(base=2)}, 10
            ctx.item_count.return_value = 14
            stage = iter(["ready", "before", "after the change", "put back"])
            counts = {"ready": 0, "before": 0, "after the change": 7, "put back": 0}
            now = {}

            def read_list(*_):
                now["when"] = next(stage)
                return [text for text, _ in lists[now["when"]]]

            def count_field(_, menu, path):
                # entryList.N.count: the menu's own number; the entry text is the bare name.
                return lists[now["when"]][int(path.split(".")[-2])][1]

            ctx.menu_var.side_effect = count_field

            ctx.container_items.side_effect = lambda *_: {0xF: counts[now["when"]]}
            ctx.world_change_reaches_guest.side_effect = lambda *args, during: during()
            world = world_changes.SharedWorld(ctx)
            with patch.object(world_changes, "opened_container", return_value=contextlib.nullcontext()) as opened, \
                    patch.object(world_changes, "list_texts", read_list):
                world.expect_reaches_guest("add items")  # one read a stage: a stale list is never read again
            opened.assert_called_once_with(ctx, "client", 10)
            self.assertEqual(ctx.world_change_reaches_guest.call_args.args[-1], {10: dict(base=2)})
            return world.problems

        shown = {"ready": [("Gold", 14.0)], "before": [("Gold", 14.0), ("Iron Dagger", 1.0)],
                 "after the change": [("Gold", 14.0), ("Gold", 7.0)], "put back": [("Gold", 14.0)]}
        self.assertEqual(run(shown), [])
        self.assertEqual(run(dict(shown, **{"after the change": [("Gold", 14.0)]})),
                         ["add items: menu after the change Gold stacks listed [14], expected [7, 14]"])
        # Both stacks listed, but at another count than their holders'.
        self.assertEqual(run(dict(shown, **{"after the change": [("Gold", 14.0), ("Gold", 1.0)]})),
                         ["add items: menu after the change Gold stacks listed [1, 14], expected [7, 14]"])

    def test_coins_go_into_the_small_chest_not_the_lowest_id(self):
        # C2CE4, the lowest CONT, listed 2158 entries, more than menu_texts reads.
        from .common import VIEWED_CHEST_BASE, WORLD_CHANGES
        from .actions.physics import PhysicsActions as Physics
        spec = next(change for change in WORLD_CHANGES if change[0] == "add items")[1]
        row = lambda base: dict(type=28, has_3d=True, flags=0, base=base)
        refs = {0xC2CE4: row(0xC2CDF), 0x10DA00: row(VIEWED_CHEST_BASE)}
        self.assertEqual(Physics.pick_reference(offline(1), refs, *spec), 0x10DA00)
        with self.assertRaises(Inconclusive):
            Physics.pick_reference(offline(1), {0xC2CE4: row(0xC2CDF)}, *spec)

    def test_the_list_is_read_once_its_entries_can_be_read(self):
        # The list state read 2 a moment before its entries had a length.
        def run(replies):
            ctx = offline(1)
            ctx.world_state.return_value, ctx.pick_reference.return_value = {10: dict(base=2)}, 10
            ctx.item_count.return_value = 14
            ctx.container_items.return_value = {0xF: 0}
            ctx.world_change_reaches_guest.side_effect = lambda *args, during: during()
            ctx.game.return_value.rpc.side_effect = replies
            ctx.menu_var.return_value = 14.0
            polls = []

            def wait_for(label, read, seconds, *, explain=None):
                for _ in range(3):
                    polls.append(label)
                    if read():
                        return
                raise TestFailure(f"Timed out after {seconds}s: {label} {explain() if explain else ''}")

            ctx.wait_for = wait_for
            world = world_changes.SharedWorld(ctx)
            with patch.object(world_changes, "opened_container", return_value=contextlib.nullcontext()):
                world.expect_reaches_guest("add items")
            return world, polls

        unbuilt, listed = dict(ok=True, value=None), dict(ok=True, value=["Gold (14)"])
        world, polls = run([unbuilt, listed] + [listed] * 3)
        self.assertEqual(polls.count("[guest] the chest's entries can be read"), 2)
        self.assertEqual(world.gaps, [])
        world, _ = run([unbuilt] * 3)
        self.assertEqual(len(world.gaps), 1)
        self.assertIn("entries can be read", world.gaps[0])

    def test_an_opened_door_must_show_open_then_close_on_both_games(self):
        # A door still swinging read [] vs [], which passed.
        def events(host, guest, expected):
            ctx = offline(1)
            ctx.object_events.side_effect = lambda game, since, ref: host if game == "" else guest
            with patch.object(actions, "change_result", lambda _, label, read, compare, **__: compare(read())):
                return actions.change_events(ctx, {"": 0, "client": 0}, 7, "open", expected)

        opened, restored = actions.OPENED, actions.PUT_BACK
        self.assertEqual(events(["activate", "open"], ["open"], opened), {})
        self.assertEqual(events(["activate", "open", "activate", "close"], ["open", "close"], restored), {})
        # The host's own opening re-sets the door's lock, unchanged, straight after its activation.
        self.assertEqual(events(["activate", "lock_changed", "open"], ["open"], opened), {})
        self.assertEqual(events(["activate", "lock_changed", "open", "activate", "lock_changed", "close"],
                                ["open", "close"], restored), {})
        for host, guest, why in (([], [], "guest [], expected ['open']; host activated 0"),
                                 (["activate", "open"], [], "['open'] vs []"),
                                 (["activate", "open"], ["activate", "open"], "vs ['activate', 'open']"),
                                 (["activate", "activate", "open"], ["open"], "host activated 2 times, expected 1"),
                                 (["activate", "open", "lock_changed"], ["open", "lock_changed"], "expected ['open']"),
                                 # Only the one straight after the host's activation: any other is still seen.
                                 (["activate", "open", "lock_changed"], ["open"], "['open', 'lock_changed'] vs ['open']"),
                                 (["lock_changed", "activate", "open"], ["open"], "['lock_changed', 'open'] vs"),
                                 (["activate", "lock_changed", "open"], ["lock_changed", "open"], "expected ['open']")):
            self.assertIn(why, events(host, guest, opened).get("events", ""))
        # Every other change still compares the whole lists.
        self.assertEqual(events(["lock_changed"], [], None), {"events": "['lock_changed'] vs []"})

    def test_the_list_shows_a_stack_for_each_holder_at_its_count(self):
        from .checks import menus as rules
        # The menu's counts are numbers (menu_var), the entry text the bare name.
        row = dict(counts=[7.0, 14.0], held=dict(player=14, container=7))
        self.assertEqual(rules.stacks_shown(row, "Gold"), [])
        self.assertTrue(rules.stacks_shown(dict(row, held=dict(player=14, container=0)), "Gold"))
        self.assertTrue(rules.stacks_shown(dict(row, counts=[1.0, 1.0]), "Gold"))
        self.assertEqual(rules.stacks_shown(dict(counts=[1.0], held=dict(player=1, container=0)), "Gold"), [])
        for bad in (dict(row, counts=[None, 14.0]), dict(row, counts=[7.5, 14.0]), dict(row, counts=[True]),
                    dict(row, held=dict(player=None)), dict(row, counts=None)):
            with self.assertRaises(Missing):
                rules.stacks_shown(bad, "Gold")

    def test_a_door_is_opened_as_a_player_would_and_counts_once_it_stands_open(self):
        # The console's SetOpenState re-set 200CAAC's lock (lock_changed on the host only).
        # 402A1C2, picked instead for having no lock data, still swung, and "changed" accepted it.
        _, _, change, undo = dict((name, rest) for name, *rest in WORLD_CHANGES)["open"]
        self.assertEqual((change, undo), ("{r}.activate player", ["{r}.activate player"]))
        closed = dict(open_state=3)
        self.assertEqual(actions.host_change("open", closed, dict(open_state=1)), {})
        for swinging in (2, 4, None):
            self.assertIn("test", actions.host_change("open", closed, dict(open_state=swinging)))

    def test_a_lasting_difference_after_restoration_fails_even_when_every_change_arrived(self):
        ctx = offline(1)
        ctx.world_change_reaches_guest.return_value = ctx.created_reaches_guest.return_value = {}
        ctx.world_state.return_value, ctx.pick_reference.return_value = {1: dict(base=2)}, 1
        with (patch.object(world_changes, "compare_worlds", side_effect=[[], ["1 lock"]]),
              patch.object(world_changes.SharedWorld, "guest_views", lambda *_: contextlib.nullcontext(lambda _: {})),
              self.assertRaisesRegex(Failed, "after putting everything back: 1 lock")):
            world_changes_reach_guest.run(ctx)

    def test_loot_goes_to_the_guest_and_its_record_and_never_to_the_host(self):
        roll = {12: 3, 34: 1}
        bags = {who: {12: 0, 34: 4} for who in ("host", "guest", "guest record")}
        gained = {12: 3, 34: 5}
        row = dict(roll=roll, before=bags, after=dict(bags, **{"guest": gained, "guest record": gained}))
        self.assertEqual(bodies.looted(json.loads(json.dumps(row))), [])
        for who, after in (("host", gained), ("guest", {12: 2, 34: 6}), ("guest record", bags["host"])):
            self.assertEqual(len(bodies.looted(dict(row, after=dict(row["after"], **{who: after})))), 2)
        for broken in (dict(row, roll={}), dict(row, before=dict(bags, guest={12: None, 34: 4})),
                       dict(row, after=dict(row["after"], **{"guest record": {}}))):
            with self.assertRaises(Missing):
                bodies.looted(broken)

    def test_loot_path_opens_once_takes_once_and_ends_with_an_empty_container(self):
        model = dict(base=44, has_3d=True, hidden=False, pose={}, changes=128)
        for left, verdict in (({}, None), ({12: 1}, TestFailure)):
            ctx = offline(1)
            ctx.world_state.side_effect = [{1: dict(id=1, leveled=2, has_3d=True, flags=0, items={"C": 2})},
                                           {7: model}, {7: model}, {7: model}]
            ctx.container_items.side_effect = [{12: 2}, {12: 2}, left]
            ctx.item_count.side_effect = [0, 0, 0, 2]
            ctx.player_command.side_effect = [dict(count=0), dict(count=2)]
            ctx.menu_var.return_value = 1
            if verdict:
                with self.assertRaisesRegex(verdict, "is empty"):
                    guest_loots_hosts_roll.run(ctx)
                self.assertEqual(ctx.both_go.call_args_list, [call(leveled_loot.INN), call(HOME_CELL)])
            else:
                guest_loots_hosts_roll.run(ctx)
                self.assertEqual(ctx.both_go.call_count, 4)
            ctx.activate_on.assert_called_once_with("client", 1)
            ctx.take_from_open_container.assert_called_once_with("client")

    def test_picked_bases_collect_all_fields_and_restore_home_on_a_gap(self):
        model = dict(base=44, has_3d=True, hidden=False, nodes=["A"])
        pair = dict(host=model, guest=dict(model, base=55, hidden=True, nodes=["B"]))
        self.assertEqual(len(bodies.picked_bases({"1": pair, "2": dict(pair, guest=None)})), 4)
        self.assertFalse(bodies.picked_bases({"1": dict(host=model, guest=model)}))
        ctx = offline(1)
        ctx.world_state.side_effect = [{1: dict(changes=128)}, {}, {}]
        with self.assertRaises(Inconclusive):
            with leveled_loot.placed_leveled_items(ctx) as items:
                items.expect_same_items_on_guest()
        self.assertEqual(ctx.both_go.call_args_list[-1], call(HOME_CELL))
