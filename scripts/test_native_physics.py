"""Evidence required from both copies of the dropped tankard."""
import unittest

from coop_harness.scenarios import native_physics


def row():
    return dict(native_item=123, native_quantity=1, quantity=1, native_present=True,
                present=True, known=True, item=123, expected=0, expected_base=3,
                carried=0, carried_base=3, held=False, holder=0, body=[1, 2, 3],
                rotation=[0, 0, 0, 1], speed=0, turn_speed=0,
                physics=dict(writer=1, rest=True, action=32, tick=880))


class NativePhysicsTests(unittest.TestCase):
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
