"""Recorded inputs are unchanged. Judge their replies without a second, different read."""
import unittest
from unittest.mock import Mock

from .actions.repro import ReproActions
from .checks import Missing, recorded
from .errors import Inconclusive, TestFailure
from .session import Session


def twice(description, read, timeout, *, explain):
    if not read() and not read():
        raise TestFailure(f"{description} after {timeout}s: {explain()}")


class RecordedChecks(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        self.ctx.observe = Mock()
        self.ctx.wait_for = twice
        self.ctx.resolve = Mock(return_value=42)
        self.ctx.refresh_handles = Mock()
        self.here, self.there = {"20": {}}, {"20": {}}
        self.ctx.worlds = Mock(return_value=(self.here, self.there))
        self.ctx.handles = Mock(return_value={})

    def test_bounty_needs_a_single_matching_pair_and_returns_it(self):
        mismatch = {"host": {"2A": [0, 30]}, "guest": {"2A": [0, 0]}}
        equal = {"host": {"2A": [0, 40]}, "guest": {"2A": [20, 20]}}
        self.ctx.party_bounty = Mock(side_effect=[mismatch, equal, mismatch])
        self.assertEqual(self.ctx.expect("2a", "bounty", value=[30]), {"bounty": {"host": 40, "guest": 40}})
        self.assertEqual(self.ctx.party_bounty.call_count, 2)
        self.assertEqual(len(recorded.bounty(dict(host=0, guest=20), 30)), 2)

    def test_comparing_two_missing_fields_does_not_pass(self):
        self.here["42"] = self.there["42"] = {"state": {}}
        with self.assertRaisesRegex(Inconclusive, "missing state.dead"):
            self.ctx.expect("wolf", "actor", field="state.dead")
        self.here["42"] = self.there["42"] = {"state": {"dead": False}}
        self.assertEqual(self.ctx.expect("wolf", "actor", field="state.dead"),
                         {"state.dead": {"host": False, "guest": False}})

    def test_absent_copy_fails_but_no_reply_is_inconclusive(self):
        self.here["42"] = {"state": {"dead": False}}
        self.ctx.handles.return_value = {"wolf": {"host": 42}}
        with self.assertRaisesRegex(TestFailure, "guest.*wolf absent") as problem:
            self.ctx.expect("wolf", "actor", field="state.dead", seconds=5)
        self.assertEqual(problem.exception.verdict, "FAIL")
        self.there.clear()
        with self.assertRaisesRegex(Inconclusive, "guest.*no local player"):
            self.ctx.expect("wolf", "actor", field="state.dead", seconds=5)

    def test_places_use_the_local_position_and_distinguish_an_absent_reference(self):
        self.ctx.handles.return_value = {"cup": {"host": 40, "guest": 41}}
        self.ctx.world_state = Mock(side_effect=[{40: {"position": [1, 2, 3]}}, {}])
        with self.assertRaisesRegex(TestFailure, "guest.*absent") as problem:
            self.ctx.expect("cup", "same_place")
        self.assertEqual(problem.exception.verdict, "FAIL")
        self.here["40"] = self.there["41"] = {"placement": {"position": [1, 2, 3]}}
        self.assertEqual(self.ctx.expect("cup", "same_place"), {"apart": 0.0})

    def test_mill_is_a_reference_and_its_change_survives_the_host_moving_on(self):
        self.ctx.handles.return_value = {"mill": {"host": 72, "guest": 72}}
        self.ctx.resolve.side_effect = lambda name, game: {"hod": 42, "mill": 72}[name]
        self.here["42"] = {"ai": {"furniture": 72}}
        self.ctx.expect("hod", "actor", game="host", field="ai.furniture", value="mill")
        self.ctx.world_state = Mock(side_effect=[
            {72: {"graph": {"loaded": False}}}, {72: {"graph": {"loaded": True}}},
            {}, {72: {"graph": {"loaded": True}}},
        ])
        self.ctx.reference_follows("mill", "graph.loaded")
        self.assertEqual([c.args[0] for c in self.ctx.world_state.call_args_list], ["", "", "client", "client"])
        self.ctx.world_state = Mock(return_value={})
        with self.assertRaisesRegex(Inconclusive, "mill has no"):
            self.ctx.reference_follows("mill", "graph.loaded")

    def test_newly_loaded_target_and_actor_come_from_the_same_snapshot(self):
        self.ctx.resolve.side_effect = lambda name, game: {"wolf": 42, "deer": 43}[name]
        self.ctx.refresh_handles.side_effect = lambda pair: self.ctx.handles().update(deer={"host": 43})
        self.here["42"] = {"ai": {"target": "session 22"}}
        self.here["43"] = {"mod": {"session_id": 22}}
        self.ctx.expect("wolf", "actor", game="host", field="ai.target", value="deer")
        self.ctx.worlds.assert_called_once_with(live=True)

    def test_a_guest_only_check_cannot_use_an_old_form_without_its_host_mapping(self):
        self.here.clear()
        self.there["42"] = {"state": {"dead": True}}
        self.ctx.handles.return_value = {"wolf": {"host": 400, "guest": 42}}
        with self.assertRaisesRegex(Inconclusive, "host.*no local player"):
            self.ctx.expect("wolf", "actor", game="guest", field="state.dead", value=True)
        self.ctx.refresh_handles.assert_not_called()

    def test_equipment_order_is_free_but_hands_and_boolean_types_matter(self):
        rows = {"host": [1, 2], "guest": [2, 1]}
        self.assertFalse(recorded.actor(rows, "equipment", None, {}))
        self.assertTrue(recorded.actor(rows, "state.hands", None, {}))
        self.assertTrue(recorded.actor({"guest": 0}, "state.dead", False, {}))
        self.assertTrue(recorded.actor({"guest": float("nan")}, "rate", 0.5, {}))
        self.assertFalse(recorded.actor({"guest": 2.4999998}, "rate", 2.5, {}))

    def test_party_count_reads_the_owners_and_the_guests_record_together(self):
        self.ctx.item_count = Mock(return_value=0)
        self.ctx.player_command = Mock(return_value={"count": 0})
        result = self.ctx.expect("747fb", "party_carry", value=[0])
        self.assertEqual(result["party_carry"], dict(host=0, guest=0, record=0))
        self.assertEqual([c.args for c in self.ctx.item_count.call_args_list],
                         [("host", 0x14, 0x747FB), ("guest", 0x14, 0x747FB)])
        self.ctx.player_command.assert_called_once_with("host", {"cmd": "guest_item_count", "item": 0x747FB})
        self.ctx.player_command.return_value = {"count": 1}
        with self.assertRaisesRegex(TestFailure, "record"):
            self.ctx.expect("747fb", "party_carry", value=[0])
        self.ctx.player_command.return_value = {}
        with self.assertRaises(Inconclusive):
            self.ctx.expect("747fb", "party_carry", value=[0])

    def test_one_plain_stack_prevents_a_party_tag_pass(self):
        tagged = {"item": 41, "count": 2, "name": "[Q] Claw"}
        for game in self.ctx.games:
            game.rpc = Mock(return_value={"ok": True, "stacks": [tagged]})
        self.ctx.item_count = Mock(return_value=2)
        self.assertEqual(self.ctx.expect("29", "party_tag")["party_tag"]["guest"], ["[Q] Claw"])
        self.ctx.item_count.return_value = 3
        with self.assertRaisesRegex(TestFailure, "host.*guest"):
            self.ctx.expect("29", "party_tag")
        self.ctx.item_count.return_value = None
        with self.assertRaises(Inconclusive):
            self.ctx.expect("29", "party_tag")

    def test_missing_ownership_is_not_a_rejected_theft(self):
        stack = {"item": 41, "count": 2, "name": "Claw"}
        for game in self.ctx.games:
            game.rpc = Mock(return_value={"ok": True, "stacks": [stack]})
        with self.assertRaises(Inconclusive):
            self.ctx.expect("29", "stolen", game="guest", of="A")
        stack["owner"] = 10
        self.assertEqual(self.ctx.expect("29", "stolen", game="guest", of="A"), {"stolen": 2})

    def test_a_confirmed_failure_during_a_read_is_never_retried(self):
        self.ctx.container_items = Mock(side_effect=TestFailure("guest crashed"))
        with self.assertRaisesRegex(TestFailure, "guest crashed"):
            self.ctx.expect("chest", "items", seconds=5)
        self.ctx.container_items.assert_called_once()

    def test_crosshair_does_not_repeat_the_aim_or_reread_a_match(self):
        self.ctx.act = Mock()
        self.ctx.player_command = Mock(side_effect=[dict(state=0), dict(crosshair=5), dict(crosshair=42)])
        self.assertEqual(self.ctx.expect("horse", "crosshair", game="guest"), {"crosshair": {"guest": "2A"}})
        self.ctx.act.assert_called_once()
        self.assertEqual(self.ctx.player_command.call_count, 3)

    def test_graph_and_position_need_actual_replies_and_valid_coordinates(self):
        with self.assertRaises(Missing):
            recorded.graphs({"host": {}, "guest": {}}, "", None)
        with self.assertRaises(Missing):
            recorded.position([0, float("nan"), 2], [0, 1, 2], 3)
        self.assertEqual(recorded.position([0, 0, 0], [0, 3, 4], 5), [])
        self.assertTrue(recorded.position([0, 0, 0], [0, 3, 4], 4.9))
        self.assertTrue(recorded.graphs({"host": {"a": False}, "guest": {"a": 0}}, "", None))

    def test_no_guest_npcs_needs_a_loaded_guest_world(self):
        self.ctx.guest.read_status = Mock(return_value={"world": {}})
        with self.assertRaisesRegex(Inconclusive, "no local player"):
            self.ctx.expect("all", "guest_npcs")

    def test_no_agreement_for_an_unknown_handle(self):
        with self.assertRaisesRegex(Inconclusive, "no reference"):
            self.ctx.expect("missing", "agree")

    def test_watching_one_busy_actor_cannot_cover_a_named_actor_that_never_played(self):
        result = dict(by_owner={42: 40}, owner_updates={42: 40}, copies={}, coverage={"wolf": (40, 40)})
        self.assertEqual(recorded.stream(result, 42, 1, 10), [])
        self.assertTrue(recorded.stream(result, 43, 1, 10))
        self.assertTrue(recorded.stream(result, 42, 2, 10))
        self.assertTrue(recorded.stream(result, 42, 1, 11))

    def test_one_weather_sample_must_show_both_the_destination_and_the_transition(self):
        weather = dict(want=1, guest=dict(override=1, weather=1, last=2, pct=0.9, allowed=True, region=3))
        self.assertFalse(recorded.weather(weather, fading=True, previous=2))
        self.assertTrue(recorded.weather(weather, shown=True))
        self.assertTrue(recorded.weather(weather, fading=True, previous=3))
        self.ctx.weather_given = Mock(return_value=weather)
        self.assertIs(ReproActions.expect(self.ctx, "", "weather_fading", value=["2"]), weather)
        self.ctx.weather_given.assert_called_once()
