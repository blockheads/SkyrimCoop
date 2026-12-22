"""Playthrough flows: the verdict, resuming and the report."""
import argparse
import unittest
from pathlib import Path
from unittest.mock import MagicMock

from coop_harness.errors import TestFailure
from coop_harness.offline import Failed, polls


class PlaythroughFlows(unittest.TestCase):
    """docs/design/playthrough-flows.md: the verdict, resuming and the report, without Skyrim."""

    def test_a_refused_path_says_where_its_ends_landed(self):
        from coop_harness.actions.play_verbs import probe_line
        end = lambda navmesh, at, point: {"resolved": True, "navmesh": navmesh, "triangle": 7, "at": at, "point": point}
        probe = {"built": False, "incomplete": False, "virtual_nodes": 0, "nodes": 0,
                 "start": end("B6C01", [0, 0, 0], [0, 0, 0]), "goal": {"resolved": False}}
        self.assertEqual(probe_line(probe), "engine search none (0 nodes), start navmesh B6C01 tri 7 (0 off), goal on no navmesh")
        probe["goal"] = end("B6C02", [0, 0, 100], [0, 0, 40])
        self.assertIn("goal navmesh B6C02 tri 7 (60 off)", probe_line(probe))
        probe.update(same_navmesh=True, linked=True, hops=12, closed_doors_on_way=1, ledges_on_way=2, obstacles=3)
        self.assertTrue(probe_line(probe).endswith("; triangles join in 12 (1 closed doors, 2 ledges on the way), 3 obstacles; "
                                                   "doors: start's piece none, goal's none, closed none"))
        probe.update(linked=False, goal_piece=4, goal_piece_exits=0)
        self.assertIn("; no triangles join them (the goal's piece: 4 triangles, 0 links out)", probe_line(probe))
        probe["obstacle_refs"] = [{"ref": "FF000A1", "role": "copy", "actor": True, "on_navmesh": True, "distance": 120.4},
                                  {"ref": "B6D00", "actor": False, "on_navmesh": True, "distance": 900},
                                  {"ref": "1A2B", "actor": True, "on_navmesh": False, "distance": 50}]
        self.assertIn(", 3 obstacles (FF000A1 copy 120 away, B6D00 900 away); doors", probe_line(probe))
        probe["crossing"] = {"route": [[0, 0, 0], [100, 0, 0], [200, 0, 0], [300, 0, 0]], "to": [420, 0, 30], "gap": 120.0}
        self.assertTrue(probe_line(probe).endswith("; crossable by input: a 120-unit step after 4 waypoints"))
        self.assertEqual(probe_line({}), "no path probe")

    def test_a_crossing_keeps_waypoints_apart_and_ends_across_the_cut(self):
        from coop_harness.actions.play_verbs import crossing_points
        crossing = {"route": [[0, 0, 0], [10, 0, 0], [100, 0, 0], [110, 0, 0]], "to": [230, 0, 30], "gap": 120.0}
        self.assertEqual(crossing_points(crossing), [[0, 0, 0], [100, 0, 0], [110, 0, 0], [230, 0, 30]])

    def flow_ctx(self, desyncs=None):
        ctx = MagicMock()
        ctx.failure = Failed
        ctx.CURRENT_STEP = {}
        ctx.wait_for.side_effect = polls(1)
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.player_cell.return_value = 0x1234
        ctx.player_snapshot.return_value = {"placement": {"cell": 0x1234, "worldspace": 0}}
        ctx.takes_input.return_value = True
        ctx.actor_row.return_value = {"state": {}}
        ctx.game.return_value.read_status.return_value = {"network": {"round_trips": {"1": 20}}}
        ctx.game.return_value.rpc.return_value = {"perf": {"frame_ms": {"p99": 30.0, "max": 80.0}}}
        ctx.worlds.return_value = ({}, {})
        ctx.lasting_desyncs.side_effect = lambda known=(): {k: v for k, v in (desyncs or {}).items() if k not in known}
        ctx.keep_failure.return_value = Path("/results/at-failure.json")
        return ctx

    def flow(self, *steps):
        return argparse.Namespace(NAME="test-flow", DOC="A test flow.", BOOT={"save": "LateX"}, STEPS=list(steps))

    def test_what_players_see_is_visible_and_the_rest_cosmetic(self):
        from coop_harness.comparisons import actor_of, classify_problem
        who = "Faendal [host 0001348C, sid 5]"
        self.assertEqual(classify_problem(f"{who} state.dead"), "visible")
        self.assertEqual(classify_problem(f"{who} equipment"), "visible")
        self.assertEqual(classify_problem(f"{who} placement.position"), "visible")
        self.assertEqual(classify_problem(f"{who} missing"), "visible")
        self.assertEqual(classify_problem("Rabbit [client FF000812, sid 9] orphan"), "visible")
        self.assertEqual(classify_problem(f"{who} copy body: floats # units above the floor"), "visible")
        self.assertEqual(classify_problem(f"{who} ai_state.head_track"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} identity.level"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} identity.race"), "visible")
        self.assertEqual(classify_problem(f"{who} state.hands"), "visible")
        self.assertEqual(classify_problem(f"{who} values.stamina"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} placement.rotation"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} state.dead", distance=5000), "cosmetic")
        self.assertEqual(actor_of("Rabbit [client FF000812, sid 9] orphan"), ("client", 0xFF000812))

    def test_from_a_step_boots_the_checkpoint_before_it(self):
        from coop_harness.flows.flow import Step, resumable, start_index
        steps = [Step("a", None, checkpoint=True), Step("b", None), Step("c", None, checkpoint=True), Step("d", None)]
        self.assertEqual(start_index(steps, None), (0, None))
        self.assertEqual(start_index(steps, "b"), (1, "a"))
        self.assertEqual(start_index(steps, "d"), (3, "c"))
        with self.assertRaises(ValueError):
            start_index(steps, "c")  # b saved nothing
        with self.assertRaises(ValueError):
            start_index(steps, "zz")
        self.assertEqual([resumable(steps, s.name) for s in steps], [False, True, False, True])

    def test_a_failed_check_stops_the_flow_and_names_the_step(self):
        from coop_harness.flows.flow import Step, run_flow, summary, verdict
        ctx = self.flow_ctx()
        played = []
        def wrong(ctx):
            raise ctx.failure("quest not at stage 10")
        flow = self.flow(Step("arrive", lambda c: played.append("arrive"), checkpoint=True),
                         Step("talk", lambda c: played.append("talk"), [wrong]),
                         Step("leave", lambda c: played.append("leave")))
        results = run_flow(ctx, flow)
        self.assertEqual(played, ["arrive", "talk"])
        self.assertEqual([(r.name, r.verdict) for r in results], [("arrive", "PASS"), ("talk", "FAIL")])
        self.assertIn("quest not at stage 10", results[1].error)
        ctx.checkpoint.assert_called_once_with("flow-test-flow-arrive")
        self.assertEqual(verdict(results, flow.STEPS), "FAIL")
        text = summary(flow, results)
        self.assertIn("- talk: FAIL", text)
        self.assertIn("- leave: NOT RUN", text)
        self.assertIn("flows test-flow --from talk", text)
        self.assertIn(str(Path("/results/at-failure.json")), text)

    def test_a_game_gone_while_comparing_copies_fails_that_step(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.lasting_desyncs.side_effect = [{}, TestFailure("guest's world is gone")]  # gone after the start
        results = run_flow(ctx, self.flow(Step("arrive", lambda c: None), Step("talk", lambda c: None)))
        self.assertEqual([(r.name, r.verdict) for r in results], [("arrive", "FAIL")])
        self.assertIn("world is gone", results[0].error)
        ctx.keep_failure.assert_called_once()

    def test_a_difference_players_see_fails_the_step_and_the_flow_goes_on(self):
        from coop_harness.flows.flow import Step, run_flow, verdict
        later = {}
        ctx = self.flow_ctx(later)
        def appear(ctx):  # after the flow's start: new
            later["Rabbit [client FF000812, sid 9] orphan"] = "a rabbit with no owner"
            later["Faendal [host 0001348C, sid 5] animation.head_track"] = "head track differs"
        flow = self.flow(Step("arrive", lambda c: None), Step("walk", appear), Step("talk", lambda c: None))
        results = run_flow(ctx, flow)
        self.assertEqual([r.verdict for r in results], ["PASS", "SEEN", "PASS"])  # reported once, where it appeared
        self.assertEqual(results[1].visible, ["a rabbit with no owner"])
        self.assertEqual(results[1].cosmetic, ["head track differs"])
        self.assertEqual(verdict(results, flow.STEPS), "FAIL")

    def test_a_failed_sees_check_marks_the_step_seen_and_goes_on(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        def corpse(ctx):
            raise ctx.failure("enemy_1: holds differently: 37C1B: 0 (host) vs 2 (guest)")
        results = run_flow(ctx, self.flow(Step("loot", lambda c: None, sees=[corpse]), Step("leave", lambda c: None)))
        self.assertEqual([r.verdict for r in results], ["SEEN", "PASS"])
        self.assertIn("37C1B", results[0].visible[0])

    def test_a_refused_checkpoint_fails_its_step_naming_the_menus(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.checkpoint.side_effect = TestFailure("Timed out after 20s: the checkpoint and its co-save are written")
        ctx.menus.side_effect = lambda game: {"HUD Menu", "Training Menu"} if game == "" else {"HUD Menu"}
        results = run_flow(ctx, self.flow(Step("faendal", lambda c: None, checkpoint=True), Step("trader", lambda c: None)))
        self.assertEqual([(r.name, r.verdict) for r in results], [("faendal", "FAIL")])
        self.assertIn("Training Menu", results[0].error)

    def test_a_cosmetic_difference_alone_passes(self):
        from coop_harness.flows.flow import Step, run_flow, verdict
        later = {}
        ctx = self.flow_ctx(later)
        flow = self.flow(Step("walk", lambda c: later.update({"Faendal [host 0001348C, sid 5] animation.head_track": "x"})))
        self.assertEqual(verdict(run_flow(ctx, flow), flow.STEPS), "PASS")

    def test_health_fails_a_step_that_left_the_party_apart_or_stuck(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.player_snapshot.side_effect = lambda game: {"placement": {"cell": 1 if game else 2, "worldspace": 0}}
        results = run_flow(ctx, self.flow(Step("split", lambda c: None)))
        self.assertIn("different places", results[0].error)  # two interiors
        ctx = self.flow_ctx()
        ctx.player_snapshot.side_effect = lambda game: {"placement": {"cell": 1 if game else 2, "worldspace": 0x3C}}
        self.assertEqual(run_flow(ctx, self.flow(Step("outdoors", lambda c: None)))[0].verdict, "PASS")  # neighbouring cells
        ctx = self.flow_ctx()
        ctx.takes_input.side_effect = lambda game: game == ""
        ctx.menus.return_value = {"HUD Menu", "Dialogue Menu"}
        results = run_flow(ctx, self.flow(Step("stuck", lambda c: None)))
        self.assertIn("[client] stuck", results[0].error)
        ctx = self.flow_ctx()
        results = run_flow(ctx, self.flow(Step("in", lambda c: None, allow=frozenset({"together"}))))
        ctx.both_see_each_other.assert_not_called()

    def test_a_hang_fails_the_step(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.game.return_value.rpc.return_value = {"perf": {"frame_ms": {"p99": 40.0, "max": 4200.0}}}
        self.assertIn("hang", run_flow(ctx, self.flow(Step("walk", lambda c: None)))[0].error)

    def test_every_flow_lists_resumable_steps(self):
        from coop_harness.flows import flows
        from coop_harness.flows.flow import start_index
        for name, flow in flows().items():
            self.assertTrue(flow.STEPS and flow.BOOT.get("save"), name)
            for step in flow.STEPS[1:]:
                if flow.STEPS[flow.STEPS.index(step) - 1].checkpoint:
                    start_index(flow.STEPS, step.name)
