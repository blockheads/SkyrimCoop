"""The guest lifts the inn's tankard and lets it fall: the scenario on replayed readings of both games."""
import unittest
from unittest.mock import Mock, call, patch

from coop_harness.actions import carry, pickup
from coop_harness.checks import Missing, bodies
from coop_harness.errors import Inconclusive, TestFailure as Failure
from coop_harness.scenarios.physics import native_physics
from coop_harness.test_carry_evidence import views
from coop_harness.test_live_oracles import wait


class DroppedTankard(unittest.TestCase):
    @staticmethod
    def rows(x=0, z=75, *, held=False, writer=1, rest=True, action=9):
        rows = views(x, held=held)
        for row in rows.values():
            row.update(body=[x, 40, z], rotation=[0, 0, 0, 1], speed=0, turn_speed=0,
                       physics=dict(writer=writer, rest=rest, action=action, tick=900))
        return rows

    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=Failure)
        self.ctx.game.return_value.read_status.return_value = dict(player_id=2)
        self.ctx.takes_input.return_value = True
        self.ctx.act.return_value = dict(status="done")
        self.story = [self.rows(), self.rows(held=True), self.rows(z=105, held=True),
                      self.rows(writer=2, rest=False, action=8), self.rows(), self.rows()]

    def play(self):
        with (patch.object(pickup, "connect"), patch.object(carry, "place_at_tankard"), patch.object(carry, "aim"),
              patch.object(carry.Tankard, "read", side_effect=self.story), patch.object(carry, "key") as self.key,
              patch.object(carry.time, "sleep")):
            native_physics.run(self.ctx)

    def test_a_second_press_drops_it_after_both_games_saw_the_lift(self):
        self.play()
        self.assertEqual(self.key.call_args_list, [call(self.ctx, "guest", "e", 1.0), call(self.ctx, "guest", "e", 0.12)])
        spec = self.ctx.act.call_args.args[1]
        self.assertEqual((spec["turn"]["pitch"], spec["keep"]), (-24, [{"holding": carry.TANKARD}]))
        self.assertTrue(0 < spec["turn"]["rate"] <= 30)

    def test_a_broken_grip_stops_the_story_before_the_release(self):
        self.ctx.act.return_value = dict(status="failed", reason="holding broke")
        with self.assertRaisesRegex(Failure, "holding broke"):
            self.play()
        self.key.assert_called_once()

    def test_the_lift_never_starts_during_an_arrival_fade(self):
        self.ctx.takes_input.return_value = False
        with self.assertRaisesRegex(Inconclusive, "takes input"):
            self.play()
        self.key.assert_not_called()

    def test_native_final_sample_cannot_be_replaced_by_a_fresh_rest(self):
        self.story[-1] = self.rows(action=10)
        with self.assertRaisesRegex(Failure, "rest action after one second"):
            self.play()
        self.assertEqual(self.ctx.observe.call_args.kwargs["row"], self.story[-1])

    def test_the_host_can_retire_its_track_but_the_guest_rest_is_required(self):
        rows = self.rows()
        del rows["host"]["physics"]
        self.assertEqual(bodies.reliable_rest(rows, 8, 105), [])
        rows["host"]["speed"] = 8
        self.assertTrue(bodies.reliable_rest(rows, 8, 105))
        del rows["guest"]["physics"]
        with self.assertRaises(Missing):
            bodies.reliable_rest(rows, 8, 105)

    def test_either_quaternion_sign_is_the_same_pose_and_the_flight_must_come_first(self):
        rows = self.rows()
        rows["guest"]["rotation"] = [0, 0, 0, -1]
        self.assertEqual(bodies.reliable_rest(rows, 8, 105), [])
        self.assertTrue(bodies.reliable_rest(rows, 9, 105))
        for field, value in (("rotation", [1, 0, 0, 0]), ("speed", 3), ("turn_speed", 0.2), ("body", [0, 40, 80]),
                             ("held", True), ("holder", 2)):
            rows = self.rows()
            rows["guest"][field] = value
            with self.subTest(field=field):
                self.assertTrue(bodies.reliable_rest(rows, 8, 105))

    def test_the_release_is_one_shared_flight(self):
        rows = self.rows(writer=2, rest=False)
        self.assertEqual(bodies.flight(rows, 2), [])
        self.assertTrue(bodies.flight(self.rows(), 2))
        rows["host"]["physics"]["action"] -= 1
        self.assertIn("guest flight action", " ".join(bodies.flight(rows, 2)))

    def test_a_tankard_that_never_flies_or_loses_its_record_is_not_a_rest(self):
        for fault, verdict, text in ((self.rows(), Failure, "released flight"),
                                     ({who: {k: v for k, v in row.items() if k != "physics"}
                                       for who, row in self.rows().items()}, Inconclusive, "released flight")):
            self.setUp()
            self.story[3:] = [fault] * 3
            with self.subTest(verdict=verdict.__name__), self.assertRaisesRegex(verdict, text) as failure:
                self.play()
            self.assertIs(type(failure.exception), verdict)


if __name__ == "__main__":
    unittest.main()
