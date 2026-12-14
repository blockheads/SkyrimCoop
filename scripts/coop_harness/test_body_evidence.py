"""Small, replayable samples of loose bodies, ragdolls and shared references."""
import json
import math
import unittest
from unittest.mock import Mock, call, patch

from .actions import physics as actions
from .checks import Missing, bodies
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios import native_physics, physics


def one_poll(label, read, seconds, *, explain=None):
    if not read():
        raise TestFailure(f"Timed out after {seconds}s: {label} {explain() if explain else ''}")


def context():
    return Mock(failure=TestFailure, wait_for=one_poll, cleanup_errors=[])


def part(x=0, **changes):
    return dict(dict(position=[x, 0, 0], rotation=[0, 0, 0, 1], bone=[x, 0, 0], awake=False, motion=2), **changes)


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

    def test_native_final_sample_cannot_be_replaced_by_a_fresh_rest(self):
        ctx = context()
        ctx.game.return_value.read_status.return_value = dict(player_id=2)
        ctx.takes_input.return_value = True
        before = tankard()
        carrier = tankard(held=True, holder=2, position=[0, 0, 0], yaw=0)
        copy = dict(player=2, ready=True, root=carrier["position"], position=carrier["position"], yaw=0,
                    looks=True, outfit=True, hands=True, state=True, process=True)
        shown = tankard(holder=2, copies=[copy])
        flying = tankard(physics=dict(writer=2, rest=False, action=8, tick=880))
        moved = tankard(physics=dict(writer=1, rest=True, action=10, tick=901))
        ctx.act_finish.return_value = dict(status="done")
        with (patch.object(native_physics.pickup, "connect"),
              patch.object(native_physics.carry, "place_at_tankard"),
              patch.object(native_physics.carry, "key") as key, patch.object(native_physics.carry, "aim"),
              patch.object(native_physics.time, "sleep"),
              patch.object(native_physics.carry, "read", side_effect=[
                  before, before, shown, carrier, dict(shown, body=[0, 0, 30]), dict(carrier, body=[0, 0, 30]),
                  flying, flying, before, before, moved, moved]) as read,
              self.assertRaisesRegex(TestFailure, "rest action after one second")):
            native_physics.run(ctx)
        self.assertEqual(key.call_args_list, [call(ctx, "guest", "e", 1.0), call(ctx, "guest", "e", 0.12)])
        self.assertEqual(read.call_count, 12)
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["guest"], moved)

    def test_missing_tick_body_or_non_finite_read_is_inconclusive(self):
        for change in (dict(physics={}), dict(speed=math.nan), dict(body=[]), dict(rotation=[1]), dict(holder=False)):
            with self.subTest(change=change), self.assertRaises(Missing):
                bodies.reliable_rest(dict(host=tankard(), guest=tankard(**change)), 8, 13)
        self.assertTrue(bodies.displaced(part(5), [0, 0, 0], 5))
        self.assertFalse(bodies.displaced(part(5.01), [0, 0, 0], 5))

    def test_guest_rest_is_not_reread_before_matching_the_host(self):
        ctx = context()
        ctx.body_of.side_effect = [part(10), part(10), part(11, rotation=[0, 0, 0, -1]), part(10), part(12)]
        with self.assertRaisesRegex(TestFailure, "stays at its own rest"):
            actions.PhysicsActions.guest_own_lies_as_host(ctx, 7, [0, 0, 0], "pushed")
        self.assertEqual([c.args[0] for c in ctx.body_of.call_args_list], ["client", "client", "", "", "client"])

    def test_keyframed_hold_compares_both_bodies_once_and_always_releases_movement(self):
        ctx = context()
        ctx.clear_way.return_value = 180
        ctx.my_position.return_value = [0, -121, 0]
        ctx.body_of.side_effect = [part(20), part()]
        with self.assertRaisesRegex(TestFailure, "position .*still simulated"):
            actions.throw_while_walking(ctx, "client", 10, [0, 0, 0], [0, 10, 0])
        self.assertEqual(ctx.body_of.call_args_list, [call("", 10), call("client", 10)])
        ctx.release.assert_called_once_with("client", "back")
        ctx.tap.assert_not_called()

    def test_an_empty_put_back_reading_cannot_restore_an_object(self):
        ctx = context()
        ctx.world_state.return_value = {}
        with self.assertRaises(Inconclusive):
            actions.PhysicsActions.put_back(ctx, {2: ([0, 0, 0], [0, 0, 0])})
        ctx.world_state.assert_called_once_with("", [2])


class BucketChecks(unittest.TestCase):
    def test_a_corrected_fall_still_fails_on_either_game(self):
        def seen(x, z):
            return dict(feet=[0, 0, 0], bucket=dict(position=[x, 0, z]))

        held = dict(phase="held", host=seen(2, 104), guest=seen(4, 112))
        rest = dict(held, phase="rest")
        self.assertFalse(bodies.head_clearance(dict(frames=[held]), 124, False, False))
        self.assertFalse(bodies.head_clearance(dict(frames=[held, rest]), 124, True, True))
        fall = dict(phase="fall", host=seen(30, 112), guest=seen(1, 60))
        path = dict(frames=[held, fall, rest])
        self.assertEqual(len(bodies.head_clearance(path, 124, True, True)), 2)
        self.assertIn("sank", bodies.head_clearance(path, 124, False, False)[0])
        with self.assertRaises(Missing):
            bodies.head_clearance(dict(frames=[dict(held, guest=seen(20, 120))]), 124, False, False)

    def test_sideways_and_vertical_snap_back_cannot_hide_in_a_ten_second_watch(self):
        rest = dict(seconds=0, **part())
        row = dict(rest=[0, 0, 0], watch=[rest, dict(rest, position=[0, 0, -5])], placer=[1, 2, 3])
        self.assertFalse(bodies.stayed_put(row))
        row["watch"] = [rest, dict(rest, position=[5, 0, -1]), dict(rest, position=[0, 0, -6]), rest]
        self.assertEqual(len(bodies.stayed_put(row)), 2)
        with self.assertRaises(Missing):
            bodies.stayed_put(dict(row, watch=[]))

    def test_capsule_clearance_and_two_separate_drops_survive_a_clean_last_frame(self):
        swing = dict(frame=2, series=[[1, 1, 128], [2, 15, 50]])
        self.assertFalse(bodies.outside_capsule(bodies.swing_measurements(swing, None, None, 128), 15))
        pressed = dict(frame=4, series=[[t, 14, 20, 100] for t in (11, 21, 31, 41)])
        shown = dict(frame=4, series=[[10, 89], [20, 90], [30, 80], [40, 100]])
        result = bodies.swing_measurements(swing, pressed, shown, 128)
        self.assertEqual((result["falls"], result["worst"], result["matched"]), (2, 20, 4))
        self.assertEqual(len(bodies.outside_capsule(result, 15)), 2)
        for bad in ({}, dict(frame=2, series=[[10, 90]]), dict(frame=1, series=[[10, None]])):
            with self.assertRaises(Missing):
                bodies.outside_capsule(bodies.swing_measurements(swing, dict(frame=1, series=[[10, 20, 10, 99]]), bad, 128), 15)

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
        row = dict(rest=rest, copy=dict(dead=True, parts=[part(2, bone=[10, 0, 0])]))
        self.assertEqual(bodies.lying(row, 15, 10), [])
        row["copy"] = dict(dead=False, parts=[part(3, rotation=[1, 0, 0, 0], bone=[19, 0, 0])])
        self.assertEqual(len(bodies.lying(row, 15, 10)), 5)
        for parts in ([], [part(bone=None)], [part(rotation=[])], [part(position=None)]):
            with self.assertRaises(Missing):
                bodies.lying(dict(rest=rest, copy=dict(dead=True, parts=parts)), 15, 10)

    def test_timeout_uses_the_same_driver_and_bones_without_another_rpc(self):
        ctx = context()
        ctx.resolve.side_effect = [1, 2]
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, bodies=[part()], driver=dict(powered=True)),
                                                  dict(ok=True, bodies=[part(40)], driver=dict(powered=False))]
        with self.assertRaisesRegex(TestFailure, "bone 0"):
            actions.PhysicsActions.ragdoll_lies_as_owner(ctx, "", 1, "client", 2)
        event = ctx.observe.call_args.kwargs
        self.assertTrue(event["row"]["rest"]["driver"]["powered"])
        self.assertFalse(event["row"]["copy"]["driver"]["powered"])
        self.assertEqual(event["differences"], bodies.lying(event["row"], actions.BONE_ON_BODY, actions.BONE_APART))
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)

    def test_knockdown_needs_a_real_delayed_pose_and_one_state_per_actor_per_poll(self):
        for delay in (0.05, 0.6):
            with self.assertRaises(Missing):
                bodies.knockdown_pose(dict(owner=[part()], copy=[part()], age=delay))
        for parts, expected in (([part(4)], None), ([part(5)], TestFailure), ([], Inconclusive)):
            ctx = context()
            ctx.actor_snapshot.side_effect = [dict(state=dict(knock=k)) for k in (1, 1, 1, 1, 0, 0)]
            ctx.ragdoll_of.side_effect = [[part()], parts, [part()], parts]
            ctx.wait_for = lambda label, read, timeout, **kw: any(read() for _ in range(3))
            with patch.object(actions.time, "monotonic", side_effect=[0, 0.12, 1.1]):
                if expected:
                    with self.assertRaises(expected) as failure:
                        actions.follow_fall(ctx, "", 1, "client", 2)
                    self.assertIs(type(failure.exception), expected)
                else:
                    actions.follow_fall(ctx, "", 1, "client", 2)
                    self.assertEqual(ctx.actor_snapshot.call_count, 4)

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
        row.update(jitter="shake", worst=26, snaps=[dict(jump=14)],
                   motion=dict(spins=[dict(start=0.1, worst=31)], getups=[(1, None)]))
        self.assertEqual(len(bodies.trace_problems(row, getup=0.25, stray=25)), 5)
        with self.assertRaises(Missing):
            bodies.trace_problems(dict(owner=view, copy=dict(frames=5, bodies=0)))


class SharedWorld(unittest.TestCase):
    def test_known_fields_and_a_transient_difference_leave_only_the_persistent_one(self):
        ctx = context()
        quick = {"1": dict(hidden="yes", base="a"), "2": dict(lock="closed")}
        ctx.shared_world_differences.side_effect = [quick, quick, {"1": dict(hidden="no", base="b"), "2": dict(items="late")}]
        with patch.object(actions.time, "monotonic", side_effect=[1, 2, 5]):
            result = actions.PhysicsActions.check_world(ctx, {("1", "hidden")})
        self.assertEqual(result, {"1": dict(base="b")})
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["persistent"], result)
        ctx.shared_world_differences.side_effect = [{}]
        self.assertEqual(actions.PhysicsActions.check_world(ctx), {})

    def test_an_empty_world_is_not_agreement_but_an_absent_requested_object_is_readable(self):
        ctx = context()
        ctx.game.return_value.rpc.return_value = dict(ok=True, references=[])
        with self.assertRaises(Inconclusive):
            actions.PhysicsActions.world_state(ctx, "")
        self.assertEqual(actions.PhysicsActions.world_state(ctx, "", [10]), {})
        ctx.sample_worlds.return_value = ({1: dict(cell=1)}, {2: dict(cell=2)}, [], [])
        with self.assertRaises(Inconclusive):
            actions.PhysicsActions.shared_world_differences(ctx)

    def test_event_timeout_keeps_order_and_both_sides_without_rereading(self):
        ctx = context()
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

    def test_host_undo_with_a_stale_count_is_not_issued_twice(self):
        ctx = context()
        ctx.world_state.return_value = {10: dict(items={"F": 14})}
        ctx.guest_matches.return_value = {}
        fields = {}
        actions.undo_change(ctx, 10, dict(items={"F": 7}), ["{r}.removeitem F 7"], dict(r="A"), fields)
        self.assertIn("restore host", fields)
        ctx.console_on.assert_called_once_with("", "A.removeitem F 7")
        ctx.world_state.assert_called_once_with("", [10])

    def test_bad_setup_is_inconclusive_and_a_real_difference_takes_priority(self):
        for fields, verdict in ((dict(stage="blocked"), Inconclusive), (dict(gap="missing", lock="bad"), TestFailure)):
            ctx = context()
            ctx.world_state.return_value = {1: dict(base=2)}
            ctx.sample_worlds.return_value = ({1: dict(id=1)}, {1: dict(id=1)}, [], [])
            ctx.world_change_reaches_guest.return_value = fields
            ctx.pick_reference.return_value = 1
            ctx.created_reaches_guest.return_value = {}
            with self.assertRaises(verdict) as failure:
                physics.scenario_world_changes_reach_guest(ctx)
            self.assertIs(type(failure.exception), verdict)
            self.assertEqual(ctx.world_change_reaches_guest.call_count, len(physics.WORLD_CHANGES))

    def test_loot_roll_requires_actual_bag_counts_and_a_nonempty_roll(self):
        row = dict(roll={12: 3, 34: 1}, before={12: 0, 34: 4}, after={12: 3, 34: 5})
        self.assertEqual(bodies.looted(json.loads(json.dumps(row))), [])
        self.assertEqual(len(bodies.looted(dict(row, after={12: 2, 34: 6}))), 2)
        with self.assertRaises(Missing):
            bodies.looted(dict(row, roll={}))
        with self.assertRaises(Missing):
            bodies.looted(dict(row, before={12: None, 34: 4}))

    def test_loot_path_opens_once_takes_once_and_records_the_final_chest(self):
        ctx = context()
        ctx.world_state.return_value = {1: dict(id=1, leveled=2, has_3d=True, flags=0, items={"C": 2})}
        ctx.container_items.side_effect = [{12: 2}, {12: 2}, {}, {}]
        ctx.item_count.side_effect = [0, 2]
        ctx.menu_var.return_value = 1
        ctx.takes_input.return_value = True
        physics.scenario_guest_loots_hosts_roll(ctx)
        ctx.activate_on.assert_called_once_with("client", 1)
        ctx.tap_key.assert_called_once_with("client", physics.TAKE_ALL_KEY)
        self.assertEqual(ctx.item_count.call_count, 2)
        self.assertEqual(ctx.observe.call_args.kwargs["row"], dict(host={}, guest={}))
        self.assertEqual(ctx.both_go.call_count, 2)

    def test_picked_bases_collect_all_fields_and_restore_home_on_a_gap(self):
        model = dict(base=44, has_3d=True, hidden=False, nodes=["A"])
        pair = dict(host=model, guest=dict(model, base=55, hidden=True, nodes=["B"]))
        self.assertEqual(len(bodies.picked_bases({"1": pair, "2": dict(pair, guest=None)})), 4)
        self.assertFalse(bodies.picked_bases({"1": dict(host=model, guest=model)}))
        ctx = context()
        ctx.world_state.side_effect = [{1: dict(changes=128)}, {}, {}]
        with self.assertRaises(Inconclusive):
            physics.scenario_placed_leveled_items_are_hosts(ctx)
        self.assertEqual(ctx.both_go.call_args_list[-1], call(physics.HOME_CELL))
