"""Evidence required from both copies of the dropped tankard."""
import unittest
from unittest.mock import Mock, patch

from coop_harness.scenarios import carry, native_physics


def row():
    return dict(native_item=123, native_quantity=1, quantity=1, native_present=True,
                present=True, known=True, item=123, expected=0, expected_base=3,
                carried=0, carried_base=3, held=False, holder=0, body=[1, 2, 3],
                rotation=[0, 0, 0, 1], speed=0, turn_speed=0,
                physics=dict(writer=1, rest=True, action=32, tick=880))


class NativePhysicsTests(unittest.TestCase):
    def test_the_lift_never_starts_during_an_arrival_fade(self):
        ctx = Mock()
        ctx.game.return_value.read_status.return_value = dict(player_id=2)
        ctx.takes_input.return_value = False
        ctx.wait_for.side_effect = lambda label, check, timeout, **kw: check() or self.fail("not ready")
        ctx.player_command.return_value = dict(row(), cell=carry.INN)
        with (patch.object(native_physics.pickup, "connect"), patch.object(carry, "aim"),
              self.assertRaisesRegex(AssertionError, "not ready")):
            native_physics.run(ctx)
        ctx.takes_input.assert_called_with("guest")
        ctx.hold_key.assert_not_called()

    def lift(self):
        ctx = Mock(failure=RuntimeError)
        ctx.game.return_value.read_status.return_value = dict(player_id=2)
        loose = dict(row(), cell=carry.INN)
        guest = dict(loose, holder=2, held=True, position=[0, 0, 0], yaw=0)
        copy = dict(player=2, ready=True, root=guest["position"], position=guest["position"], yaw=0,
                    looks=True, outfit=True, hands=True, state=True, process=True)
        host = dict(loose, holder=2, copies=[copy])
        ctx.console_on.side_effect = lambda who, line: self.assertNotIn("setangle", line)
        ctx.wait_for.side_effect = lambda label, check, seconds, **kw: self.assertTrue(check(), label)
        ctx.act_start.return_value = 7
        high = [2, 0, 42]
        ctx.player_command.side_effect = [loose, loose, loose, loose, host, guest,
                                          dict(host, body=high), dict(guest, body=high)]
        return ctx

    def test_release_needs_a_second_press_after_both_games_see_the_lift(self):
        ctx = self.lift()
        ctx.act_finish.return_value = dict(status="done")

        def stop_at_flight(label, check, seconds, **kw):
            if "released flight" in label:
                raise RuntimeError("flight")
            self.assertTrue(check(), label)

        ctx.wait_for.side_effect = stop_at_flight
        with (patch.object(native_physics.pickup, "connect"), patch.object(carry, "aim"),
              self.assertRaisesRegex(RuntimeError, "flight")):
            native_physics.run(ctx)
        self.assertEqual([c.args for c in ctx.hold_key.call_args_list], [("guest", "e", 1.0), ("guest", "e", 0.12)])

    def test_lift_checks_the_grip_through_the_turn_and_does_not_tap_if_it_broke(self):
        ctx = self.lift()
        ctx.act_finish.return_value = dict(status="failed", reason="holding broke")
        with (patch.object(native_physics.pickup, "connect"), patch.object(carry, "aim"),
              self.assertRaisesRegex(RuntimeError, "holding broke")):
            native_physics.run(ctx)

        who, spec = ctx.act_start.call_args.args
        self.assertEqual(who, "guest")
        self.assertEqual(spec["turn"]["pitch"], -24)
        self.assertTrue(0 < spec["turn"]["rate"] <= 30)
        self.assertIn({"holding": carry.TANKARD}, spec["keep"])
        self.assertIn("aimed", spec["until"])
        self.assertEqual(ctx.act_finish.call_args.args[:2], ("guest", 7))
        ctx.hold_key.assert_called_once_with("guest", "e", 1.0)

    def test_the_release_is_a_shared_flight_before_rest(self):
        rows = dict(host=row(), guest=row())
        self.assertFalse(native_physics.released(rows, 2))
        for item in rows.values():
            item["physics"].update(rest=False, writer=2)
        self.assertTrue(native_physics.released(rows, 2))
        rows["host"]["physics"]["action"] -= 1
        self.assertFalse(native_physics.released(rows, 2))

    def test_host_can_trim_the_pose_after_the_reliable_rest(self):
        rows = dict(host=row(), guest=row())
        del rows["host"]["physics"]
        self.assertTrue(native_physics.resting(rows, 31, 35))
        rows["host"]["speed"] = 8
        self.assertFalse(native_physics.resting(rows, 31, 35))
        rows["host"] = row()
        rows["host"]["physics"].update(action=33)
        self.assertFalse(native_physics.resting(rows, 31, 35))
        del rows["host"]["physics"]
        del rows["guest"]["physics"]
        self.assertFalse(native_physics.resting(rows, 31, 35))

    def test_same_pose_in_either_quaternion_representation_and_a_new_rest(self):
        rows = dict(host=row(), guest=row())
        rows["guest"]["rotation"][-1] = -1
        self.assertTrue(native_physics.resting(rows, 31, 35))
        self.assertFalse(native_physics.resting(rows, 32, 35))
        self.assertFalse(native_physics.resting(rows, 31, 4))
        for name, value in (("rotation", [1, 0, 0, 0]), ("speed", 3), ("turn_speed", 0.2),
                            ("body", [1, 2, 8]), ("held", True), ("physics", {})):
            with self.subTest(field=name):
                rows["guest"] = {**row(), name: value}
                self.assertFalse(native_physics.resting(rows, 31, 35))
