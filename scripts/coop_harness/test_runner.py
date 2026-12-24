"""Scenario selection, checkpoints, batches and failure cleanup, without Skyrim."""
import argparse
import contextlib
import csv
import io
import json
import os
import re
import subprocess
import time
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

from coop_harness import Session
from coop_harness.common import ROOT
from coop_harness.comparisons import loose_items
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.registry import Registry
from coop_harness.offline import Failed, polls
from coop_harness.source_tags import FILE_TAGS, FOLDER_TAGS, PATTERN_TAGS, tags_for


class ScenarioRunner(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    def runner_fixture(self, action=lambda session: None):
        session = self.session
        files = tempfile.TemporaryDirectory()
        self.addCleanup(files.cleanup)
        session.host.control = Path(files.name)
        session.new_run_dir = lambda kind: Path(tempfile.mkdtemp(dir=files.name))
        session.collect_logs = Mock()
        session.trail_marks = Mock(return_value={})
        session.registry = Registry()
        session.registry.add("first", ["inventory"], action)
        session.registry.add("next", ["inventory"], lambda session: None)
        for name, value in dict(lock_order_reports={}, check_dialogue_trace=[], settle_baseline=[], check_world={},
                                sample_worlds=[{}, {}],
                                comparison_checks=None, keep_failure=None, replay_refusals_line="").items():
            setattr(session, name, Mock(return_value=value))
        for game in session.games:
            game.read_status = Mock(return_value={"game": game.name or "host", "unverified_callers": 0,
                                                  "copy_waits": {"late": []}})
        session.observe = Mock()
        return session

    def test_restart_boots_with_the_recorded_arguments(self):
        session = self.runner_fixture()
        with tempfile.TemporaryDirectory() as directory:
            session.host.control = Path(directory)
            boot = {"cell": "QASmoke", "save": None, "level": None, "npc": "", "seconds": 30,
                    "boot_timeout": 240, "world_timeout": 180}
            (Path(directory) / "boot.json").write_text(json.dumps(boot))
            session.stop_duo, session.command_duo = Mock(), Mock()
            session.restart_duo()
            session.stop_duo.assert_called_once()
            booted = session.command_duo.call_args.args[0]
            self.assertEqual((booted.cell, booted.keep_running, booted.boot_timeout), ("QASmoke", True, 240))
            (Path(directory) / "boot.json").write_text(json.dumps(dict(boot, load_only=True)))
            with self.assertRaisesRegex(Inconclusive, "no baseline"):
                session.restart_duo()
            session.stop_duo.assert_called_once()
            (Path(directory) / "boot.json").unlink()
            with self.assertRaisesRegex(TestFailure, "no boot.json"):
                session.restart_duo()

    def test_registration_is_unique_and_has_a_fixture(self):
        registry = Registry()
        registry.add("ordinary", ["inventory"], lambda session: None)
        registry.add("story", ["late-save"], lambda session: None)
        self.assertEqual(registry["ordinary"].fixture, "baseline")
        self.assertEqual(registry["story"].fixture, "saved-story")
        with self.assertRaisesRegex(ValueError, "duplicate flow"):
            registry.add("ordinary", ["hands"], lambda session: None)

    def test_tags_select_each_canonical_flow_once_and_old_names_are_rejected(self):
        names = self.session.scenario_names([], "hands,inventory")
        self.assertEqual(len(names), len(set(names)))
        self.assertEqual(names.count("player-equipment-guest"), 1)
        self.assertEqual(self.session.scenario_names(["player-equipment-guest"] * 2, None), ["player-equipment-guest"])
        for obsolete in ("equip-host-player", "equip-client-player", "draw-host-player", "draw-client-player",
                         "equip-host-npc", "repair-equipment-drift"):
            with self.assertRaises(TestFailure):
                self.session.scenario_names([obsolete], None)

    def test_fixture_and_account_selection_boundaries_survive(self):
        session = self.session
        default = session.scenario_names([], None)
        for name in default:
            tags = session.registry[name].tags
            self.assertNotIn("late-save", tags)
            if "input" in tags:
                self.assertIn("gate", tags, "other keyboard scenarios require an explicit selection")
        tagged = session.scenario_names([], "session")
        self.assertTrue(all("restart" not in session.registry[n].tags for n in tagged))
        with self.assertRaisesRegex(TestFailure, "unknown tag"):
            session.scenario_names([], "does-not-exist")

    def test_a_pass_with_a_note_is_a_pass(self):
        # A scene that could not get home passes, the duo booted again after it.
        from coop_harness.runner import passed
        self.assertTrue(passed("PASS"))
        self.assertTrue(passed("PASS [broke the baseline: duo booted again]"))
        self.assertFalse(passed("FAIL (action: nope) [broke the baseline: duo booted again]"))
        self.assertFalse(passed("NOT RUN (--fail-fast)"))

    def test_refusals_are_reported_when_an_action_fails(self):
        session = self.runner_fixture(lambda ctx: (_ for _ in ()).throw(ctx.failure("failed action")))
        session.replay_refusals_line = Mock(return_value="client FF001234 IdleStopInstant x1")
        result = session.run_flow("first", {})
        self.assertTrue(result.failures)
        self.assertEqual(result.notes, ["copies refused replayed animations: client FF001234 IdleStopInstant x1"])

    def test_differences_outside_a_scenarios_own_checks_are_noted_not_lost(self):
        from coop_harness.runner import Runner
        ctx = Mock(spec=["check_desync", "check_dialogue_trace", "check_world", "look_again", "world_sync_problems", "wait_for", "observe", "failure"],
                   failure=Failed)
        ctx.wait_for.side_effect = polls(1)
        ctx.world_sync_problems.return_value = ctx.check_dialogue_trace.return_value = []
        ctx.check_desync.return_value, ctx.check_world.return_value = ["a wolf differs"], {"barrel": dict(base="b")}
        ctx.look_again.side_effect = lambda world: world
        Runner.comparison_checks(ctx, frozenset(), notes := [], own_checks=True)
        self.assertRegex(" ".join(notes), "a wolf differs.*barrel")
        with self.assertRaisesRegex(Failed, "a wolf differs"):
            Runner.comparison_checks(ctx, frozenset(), [])

    def test_the_end_comparison_fails_only_what_a_second_look_still_finds_apart(self):
        from coop_harness.runner import Runner
        ctx = Mock(failure=Failed, SCENE_APART=set(), SCENE_KNOWN_WORLD=set())
        ctx.wait_for.side_effect = polls(1)
        ctx.world_sync_problems.return_value = ctx.check_dialogue_trace.return_value = ctx.check_desync.return_value = []
        ctx.check_world.return_value = {"plate": dict(pose="down"), "blade": dict(pose="hangs")}
        ctx.look_again.return_value = {}
        Runner.comparison_checks(ctx, frozenset(), [])
        ctx.look_again.return_value = {"blade": dict(pose="hangs")}
        with self.assertRaisesRegex(Failed, r"\(1 references\): blade"):
            Runner.comparison_checks(ctx, frozenset(), [])

    def test_a_loose_item_apart_at_the_start_fails_a_played_scenario_by_name(self):
        from coop_harness.actions.repro import ReproActions
        from coop_harness.runner import Runner
        gem, door = "E607D (SLGM 2E4E3)", "1A6F4 (DOOR 31897)"
        apart = {gem: {"position": "a vs b"}}
        scroll = {"3C5A9 (SCRL A44AE)": {"position_3d": "- vs b"}}
        dropped = {"created MISC 747FB at (1, 2, 3) (FF000DBD on client)": {"present": "client only"}}
        passes = {gem: {"changes": "0x401 vs -"}, door: {"position": "a vs b"}}
        for scenes, failing in (([apart], [gem]), ([scroll], ["3C5A9"]), ([dropped], ["created MISC 747FB"]), ([passes], []),
                                ([apart, {}], [gem]), ([apart, scroll], ["3C5A9", gem]), ([passes, {}], [])):
            for own_checks in (False, True):
                ctx = Mock(failure=Failed)
                ctx.scene_start.return_value = ctx.name_nearby.return_value = {}
                ctx.wait_for.side_effect = polls(1)
                ctx.world_sync_problems.return_value = ctx.check_dialogue_trace.return_value = ctx.check_desync.return_value = []
                ctx.check_world.side_effect = [*scenes, {}]
                with self.subTest(scenes=scenes, own_checks=own_checks):
                    for _ in scenes:
                        ReproActions.scene(ctx)
                    if not failing:
                        Runner.comparison_checks(ctx, frozenset(), [], own_checks=own_checks)
                        continue
                    with self.assertRaisesRegex(Failed, "at the start: " + ".*".join(map(re.escape, failing))):
                        Runner.comparison_checks(ctx, frozenset(), [], own_checks=own_checks)

    def test_a_loose_item_gone_from_both_games_fails_even_beside_own_checks(self):
        from coop_harness.actions.repro import ReproActions
        from coop_harness.runner import Runner
        def item(form, **row):
            return {form: {"id": form, "base": 0x319E5, "type": 32, "flags": 0, "has_3d": True, "collision": [{"motion": 3}], **row}}
        ladle, plate, gone = item(1), item(2), dict(has_3d=False, collision=[], flags=0x82B)
        for own_checks in (False, True):
            ctx = Mock(failure=Failed, SCENE_KNOWN_WORLD=set(), LOOSE_ITEMS=loose_items(ladle, ladle))
            ctx.scene_start.return_value = ctx.name_nearby.return_value = ctx.check_world.return_value = {}
            ctx.world_sync_problems.return_value = ctx.check_dialogue_trace.return_value = ctx.check_desync.return_value = []

            def ends(world):
                ctx.WORLDS_READ = (world, world)
                Runner.comparison_checks(ctx, frozenset(), [], own_checks=own_checks)
            ends(ladle)
            with self.assertRaisesRegex(Failed, "gone from both games: 1 "):
                ends(item(1, **gone))
            # A scene elsewhere: the ladle's cell is not loaded, the plate lies there.
            ctx.WORLDS_READ = (plate, plate)
            ReproActions.scene(ctx)
            ends(plate)
            with self.assertRaisesRegex(Failed, "gone from both games: 2 "):
                ends(item(2, **gone))
            # A second scene in the same place does not forget what the first one saw.
            ctx.WORLDS_READ = (item(2, **gone),) * 2
            ReproActions.scene(ctx)
            with self.assertRaisesRegex(Failed, "gone from both games: 2 "):
                ends(item(2, **gone))

    def test_a_loose_item_apart_in_the_baseline_fails_a_played_scenario(self):
        apart = {("E607D (SLGM 2E4E3)", "position")}
        session = self.runner_fixture()
        session.comparison_checks = Mock()
        for first, answers in ((True, {"E607D (SLGM 2E4E3)"}), (False, set())):  # the pair's first scenario alone
            session.run_flow("first", apart, first=first)
            self.assertEqual(session.SCENE_APART, answers)

    def test_a_scenes_loose_item_apart_is_told_after_the_scenarios_own_differences(self):
        from coop_harness.runner import Runner
        ctx = Mock(failure=Failed, SCENE_APART={"E607D (SLGM 2E4E3)"}, SCENE_KNOWN_WORLD=set(), LOOSE_ITEMS={})
        ctx.world_sync_problems.return_value = []
        ctx.check_desync.side_effect = [["the guest's copy"], []]
        ctx.check_dialogue_trace.return_value = ctx.check_world.return_value = []
        for told in ("desync afterwards", "at the start: E607D"):
            with self.assertRaisesRegex(Failed, told):
                Runner.comparison_checks(ctx, frozenset(), [])

    def test_a_scenario_does_not_answer_for_an_earlier_ones_scenes(self):
        session = self.runner_fixture()
        session.SCENE_APART = {"E607D (SLGM 2E4E3)"}
        self.assertFalse(session.run_flow("first", {}).failures)
        self.assertEqual(session.SCENE_APART, set())

    def test_the_result_and_the_screen_take_the_comparisons_notes(self):
        session = self.runner_fixture()
        session.registry.add("vision", ["quests", "host-moving-bodies"], lambda session: None)
        session.comparison_checks = Mock(side_effect=lambda known, notes, **_: notes.append("2 compared loosely"))
        for name, host_moving in (("vision", True), ("first", False)):
            with patch("coop_harness.attempt.log") as output:
                result = session.run_flow(name, {})
            self.assertFalse(result.failures)
            self.assertEqual(session.comparison_checks.call_args.kwargs["host_moving"], host_moving)
            self.assertEqual(result.notes, ["2 compared loosely"])
            output.assert_any_call("note  2 compared loosely")

    def test_a_timeout_says_what_was_seen_and_a_crash_stays_as_it_is(self):
        session = self.session
        with patch.object(session, "check_for_crash"), patch.object(session, "observe"):
            with self.assertRaisesRegex(TestFailure, r"Timed out after 0s: surfaces \(head under\)"):
                session.wait_for("surfaces", lambda: False, 0.01, explain=lambda: "head under")
        crash = TestFailure("client crashed: report")
        with patch.object(session, "check_for_crash", side_effect=crash), patch.object(session, "observe"):
            with self.assertRaises(TestFailure) as raised:
                session.wait_for("surfaces", lambda: False, 5, explain=lambda: "head under")
        self.assertIs(raised.exception, crash)

    def test_checkpoints_preserve_original_failure_before_cleanup(self):
        def action(session):
            session.wait_for("wears the sword", lambda: False, 0)
        session = self.runner_fixture(action)
        events = []
        session.keep_failure.side_effect = lambda name, error: events.append(("capture", error))
        session.settle_baseline.side_effect = lambda: events.append(("restore", None)) or []
        result = session.run_flow("first", set())
        phase, error = result.failures[0]
        self.assertEqual(phase, "action")
        self.assertEqual(error.checkpoint, "wears the sword")
        self.assertEqual(set(error.status), {"", "client"})
        self.assertEqual([event for event, _ in events], ["capture", "restore"])
        self.assertTrue(any(call.kwargs.get("description") == "wears the sword" for call in session.observe.call_args_list))

    def test_cleanup_failure_does_not_replace_action_failure(self):
        original = TestFailure("action failed")
        session = self.runner_fixture(Mock(side_effect=original))
        session.settle_baseline.side_effect = RuntimeError("cleanup broke")
        result = session.run_flow("first", set())
        self.assertIs(result.failures[0][1], original)
        self.assertEqual([phase for phase, _ in result.failures], ["action", "cleanup"])
        self.assertFalse(result.restored)

    def test_comparison_failure_is_distinct_and_until_fail_skips_restoration(self):
        session = self.runner_fixture()
        session.comparison_checks.side_effect = TestFailure("copy differs")
        result = session.run_flow("first", set(), until_fail=True)
        self.assertEqual(result.failures[0][0], "comparison")
        session.settle_baseline.assert_not_called()

    def test_saved_story_fixture_rejects_empty_or_qasmoke_homes(self):
        session = self.runner_fixture()
        session.registry.add("story", ["late-save"], lambda session: self.fail("story actions must not run"))
        for home in (None, {"cell_name": "QASmoke", "world": {}}, {"cell_name": None, "world": {}}):
            session.load_home = Mock(return_value=home)
            result = session.run_flow("story", set())
            self.assertEqual(result.failures[0][0], "setup")
            self.assertIn("requires duo --save", str(result.failures[0][1]))

    def test_setup_failure_still_attempts_cleanup(self):
        session = self.runner_fixture()
        session.lock_order_reports.side_effect = RuntimeError("status unavailable")
        result = session.run_flow("first", set())
        self.assertEqual(result.failures[0][0], "setup")
        session.settle_baseline.assert_called_once()

    def batch_fixture(self):
        session = self.runner_fixture()
        session.load_home = Mock(return_value={"world": {}})
        session.upgrade_home = Mock()
        session.trail_marks = Mock(return_value={})
        session.failure_digest = Mock(return_value="original failure")
        session.restart_duo = Mock(return_value={})
        session.checkpoint, session.retry = Mock(), Mock()
        session.save_file = Mock(return_value=Path("/nonexistent/coop-baseline.ess"))
        session.record_flow_history = Mock()
        return session

    def run_batch(self, session, **options):
        args = argparse.Namespace(names=[], tag=None, hold=0, repeat=1, shuffle=False,
                                  seed=None, fail_fast=False, dry_run=False, **options)
        with contextlib.redirect_stdout(io.StringIO()) as output, self.assertRaises(SystemExit):
            session.command_scenario(args)
        return output.getvalue()

    def test_batch_stops_after_unrestorable_world_without_expanding_allowlist(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}]
        output = self.run_batch(session, no_restart=True)
        self.assertIn("NOT RUN (first left the games off the baseline)", output)
        self.assertEqual(session.comparison_checks.call_count, 1)
        session.restart_duo.assert_not_called()

    def test_batch_boots_the_duo_again_after_unrestorable_world_and_goes_on(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}, {}]
        output = self.run_batch(session)
        session.restart_duo.assert_called_once()
        self.assertEqual(session.comparison_checks.call_count, 2)
        self.assertIn("broke the baseline: duo booted again", output)
        self.assertRegex(output, r"next\s+\S+s\s+PASS")
        self.assertIn("baseline broken by           first", output)

    def test_batch_loads_the_baseline_save_instead_of_booting(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}, {}, {}]
        with tempfile.NamedTemporaryFile(suffix=".ess") as save:
            session.save_file.return_value = Path(save.name)
            output = self.run_batch(session)
        session.checkpoint.assert_called_once_with("coop-baseline")
        session.retry.assert_called_once_with("coop-baseline")
        session.restart_duo.assert_not_called()
        self.assertIn("broke the baseline: baseline save loaded", output)
        self.assertRegex(output, r"next\s+\S+s\s+PASS")

    def test_batch_boots_when_the_loaded_save_is_still_dirty(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}, {}]
        settles = iter([[], [], ["host: player wears [1]"]])
        session.settle_baseline.side_effect = lambda **_: next(settles, [])
        with tempfile.NamedTemporaryFile(suffix=".ess") as save:
            session.save_file.return_value = Path(save.name)
            output = self.run_batch(session)
        session.retry.assert_called_once()
        session.restart_duo.assert_called_once()
        self.assertIn("broke the baseline: duo booted again", output)

    def test_batch_boots_when_the_loaded_save_leaves_the_world_different(self):
        session = self.batch_fixture()
        door = {"door": {"lock": "differs"}}
        session.check_world.side_effect = [{}, door, door, {}]
        with tempfile.NamedTemporaryFile(suffix=".ess") as save:
            session.save_file.return_value = Path(save.name)
            output = self.run_batch(session)
        session.retry.assert_called_once()
        session.restart_duo.assert_called_once()
        self.assertIn("broke the baseline: duo booted again", output)

    def test_batch_stops_when_booting_again_fails(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}]
        session.restart_duo.side_effect = TestFailure("the duo did not boot again")
        output = self.run_batch(session)
        self.assertIn("NOT RUN (first left the games off the baseline; restoring the baseline failed: the duo did not boot again)", output)

    def test_batch_off_the_baseline_at_start_boots_the_duo_again(self):
        session = self.batch_fixture()
        session.settle_baseline.side_effect = [["host: not in the baseline cell"], [], []]
        session.comparison_checks.side_effect = TestFailure("fails anyway")
        self.run_batch(session)
        session.restart_duo.assert_called_once()
        self.assertEqual(session.comparison_checks.call_count, 2)

    def test_baseline_names_items_a_flow_left_on_a_player_or_its_copy(self):
        session = self.session
        session.player_copy = Mock(return_value=0xFF000801)
        carried = {0x14: {0xF: 100}, 0xFF000801: {0xF: 100, 0x93B08: 1}}
        session.container_items = Mock(side_effect=lambda game, holder: carried[holder])
        home = {"items": {"player": {"15": 100}, "copy": {"15": 100}}}
        self.assertEqual(session.items_apart("", home), ["host: its copy carries 00093B08 1 (baseline 0)"])
        carried[0xFF000801] = {0xF: 100}
        self.assertEqual(session.items_apart("", home), [])

    def test_reset_closes_a_left_menu_and_restores_the_players_items(self):
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(return_value={}))
        session.game, session.player_snapshot = Mock(return_value=game), Mock(return_value={"equipment": []})
        session.game_state, session.run_console, session.put_player = Mock(return_value={}), Mock(), Mock()
        session.container_items = Mock(return_value={0x12EB7: 2, 0xA: 9})
        session.check_for_crash = Mock()
        # The Journal a flow left open: Esc closes it before anything else.
        session.menus = Mock(side_effect=[{"HUD Menu", "Cursor Menu", "Journal Menu"}] * 2 + [{"HUD Menu"}] * 3)
        session.tap_key = Mock()
        session.apply_session_inis = Mock()
        session.player_record = Mock(return_value={"magic": {"shout": "0:0"}})
        home = {"items": {"player": {str(0x12EB7): 1, str(0xA): 10}}, "equipment": [], "position": [0, 0, 0], "heading": 0}
        session.reset_player("", home)
        session.tap_key.assert_called_once_with("", 0x01)
        commands = [call.args[0] for call in session.run_console.call_args_list]
        self.assertIn("player.removeitem 00012EB7 1", commands)
        self.assertIn("player.additem 0000000A 1", commands)

    def test_discovery_commands_need_no_running_games(self):
        scripts = Path(__file__).resolve().parent.parent
        result = subprocess.run([sys.executable, str(scripts / "coop_test.py"), "scenario", "--dry-run", "--tag", "inventory"],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(result.stdout.strip())


class TestSpeedAndTiers(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    def test_gate_includes_all_approved_launches_and_heavy_flows_stay_opt_in(self):
        from coop_harness.suite import select
        with (ROOT / "scripts/duo_scenarios.tsv").open() as ledger:
            rows = csv.DictReader(ledger, delimiter="\t", quoting=csv.QUOTE_NONE)
            approved = {row["destination"] for row in rows if row["gate_after"]}
        gate = self.session.scenario_plan([], "gate")
        self.assertEqual({flow.name for flow in select(self.session.registry, (), "gate")}, approved)
        self.assertEqual(set(gate.selected) | {flow.name for flow in gate.separate}, approved)
        default_names = set(self.session.scenario_names([], None))
        heavy_names = set(self.session.scenario_names([], "heavy"))
        self.assertFalse(default_names & heavy_names)
        self.assertTrue(set(gate.selected) <= default_names)
        self.assertIn("save-load-gate", heavy_names)
        self.assertNotIn("save-load-gate", approved)
        self.assertIn("dialogue-guest-barter-return-accepts-choice", gate.selected)
        self.assertEqual(self.session.scenario_names(["kill-moves-every"], None), ["kill-moves-every"])

    def test_journey_tier_registration_and_selection(self):
        expected = {"journey-first-session", "journey-town-visit", "journey-dungeon-trip"}
        journey_names = set(self.session.scenario_names([], "journey"))
        default_names = set(self.session.scenario_names([], None))
        gate_names = set(self.session.scenario_names([], "gate"))
        heavy_names = set(self.session.scenario_names([], "heavy"))
        self.assertEqual(journey_names, expected)
        self.assertTrue(journey_names <= default_names)
        self.assertFalse(journey_names & heavy_names)
        self.assertFalse(journey_names & gate_names)
        self.assertEqual(set(self.session.scenario_names([], "gate,journey")), gate_names | journey_names)
        for name in expected:
            self.assertEqual(self.session.registry[name].fixture, "baseline")
        self.assertNotIn("journey-first-session", self.session.scenario_names([], "session"))

    def test_flow_history_recording_and_admission_streak(self):
        from coop_harness.runner import FlowResult, read_history, summarize_history
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "flow-history.jsonl"
            self.session.history_path = lambda: path
            self.session.fold_local_history = lambda: None  # this checkout's own runs stay out of the count
            self.session.registry.add("demo-flow", [], Mock(), doc="test")

            def record(success, shuffled, commit):
                failures = [] if success else [("action", TestFailure("boom"))]
                result = FlowResult("demo-flow", 4.25, failures, True, {}, commit=commit, harness_commit=commit,
                                    launch_dirty=False, harness_dirty=False)
                self.session.record_flow_history(result, shuffled=shuffled, seed=123)

            for ok, shuf in ((True, False), (True, True), (False, True), *([(True, True)] * 5)):
                record(ok, shuf, "abc1234")
            records = read_history(path)
            self.assertEqual(len(records), 8)
            stats = summarize_history(records, gate_streak=5)["demo-flow"]
            self.assertEqual((stats["runs"], stats["passes"]), (8, 7))
            self.assertEqual(stats["shuffled_streak"], 5)
            self.assertTrue(stats["gate_ready"])
            record(True, True, "def5678")
            stats = summarize_history(read_history(path), gate_streak=5)["demo-flow"]
            self.assertEqual((stats["shuffled_streak"], stats["gate_ready"]), (1, False))
            record(False, False, "def5678")
            self.assertEqual(summarize_history(read_history(path), gate_streak=5)["demo-flow"]["shuffled_streak"], 0)

    def test_history_without_clean_revision_evidence_never_qualifies(self):
        from coop_harness.runner import summarize_history
        for missing in ("commit", "gate_eligible"):
            row = dict(name="old", passed=True, shuffled=True, commit="abc", gate_eligible=True)
            row.pop(missing)
            self.assertFalse(summarize_history([row] * 5)["old"]["gate_ready"])

    def test_flow_history_is_the_main_checkouts_and_interleaved_commits_keep_their_streaks(self):
        from coop_harness.runner import summarize_history
        with patch.dict(os.environ, {"COOP_DUO_HOME": "/shared/coop-test"}):
            self.assertEqual(self.session.history_path(), Path("/shared/coop-test/flow-history.jsonl"))
        # A checkout's own older history joins the shared file once, however often it is folded.
        from coop_harness.runner import read_history
        with tempfile.TemporaryDirectory() as directory:
            local, shared = Path(directory) / "local", Path(directory) / "shared"
            local.mkdir()
            row = {"ts": "2026-12-01T20:14:35", "name": "f", "seconds": 1.0, "passed": True, "commit": "abc"}
            (local / "flow-history.jsonl").write_text(json.dumps(row) + "\n")
            with patch("coop_harness.runner.TEST_HOME", local), patch.dict(os.environ, {"COOP_DUO_HOME": str(shared)}):
                self.session.fold_local_history()
                self.session.fold_local_history()
                self.assertEqual([r["name"] for r in read_history(shared / "flow-history.jsonl")], ["f"])
        # Two worktrees' shuffled passes at two commits, interleaved: each commit's streak counts its own.
        records = [{"name": "f", "passed": True, "shuffled": True, "commit": c, "gate_eligible": True} for c in ("a", "b") * 3]
        self.assertEqual(summarize_history(records)["f"]["shuffled_streak"], 3)

    def test_reset_clears_a_shout_the_baseline_has_none_of(self):
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(return_value={}))
        session.game, session.run_console, session.put_player = Mock(return_value=game), Mock(), Mock()
        session.menus, session.apply_session_inis = Mock(return_value=set()), Mock()
        session.game_state = Mock(return_value={})
        session.player_snapshot = Mock(return_value={
            "equipment": [0x12E46], "state": {}, "values": {},
            "placement": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 1.57]}})
        session.player_record = Mock(return_value={"magic": {"shout": "0:13E07"}})
        home = {"position": [0.0, 0.0, 0.0], "heading": 1.57, "equipment": [0x12E46], "values": {}, "voice": "0:0"}
        session.reset_player("", home)
        game.rpc.assert_any_call({"cmd": "unequip_all"})
        session.run_console.assert_called_with("player.equipitem 00012E46", _game=game)
        # 38899 (unequip_all) never touches the voice slot: it is cleared as its own step.
        game.rpc.assert_any_call({"cmd": "clear_voice"})
        # A baseline with a voice gets it back by equipping it, and a slot that is already right is left alone.
        for now, baseline in (("0:13E07", "0:2F7BA"), ("0:0", "0:0")):
            game.rpc.reset_mock()
            session.player_record.return_value = {"magic": {"shout": now}}
            session.player_snapshot.return_value["equipment"] = []
            session.reset_player("", home | {"voice": baseline})
            self.assertNotIn({"cmd": "clear_voice"}, [each.args[0] for each in game.rpc.call_args_list])

    def test_reset_makes_an_invisible_player_seen_again(self):
        # A failed guest-ivarstead-jail-mouse left the host invisible: the next flow's witness never saw it.
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(side_effect=lambda r: {"level": 1.0} if r == {"cmd": "skill", "actor": 0x14, "index": 54} else {}))
        session.game, session.run_console, session.put_player = Mock(return_value=game), Mock(), Mock()
        session.menus, session.apply_session_inis = Mock(return_value=set()), Mock()
        session.game_state = Mock(return_value={})
        session.player_snapshot = Mock(return_value={
            "equipment": [], "state": {}, "values": {},
            "placement": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 1.57]}})
        session.player_record = Mock(return_value={"magic": {"shout": "0:0"}})
        session.reset_player("", {"position": [0.0, 0.0, 0.0], "heading": 1.57, "equipment": [], "values": {}})
        session.run_console.assert_called_with("player.setav invisibility 0", _game=game)

    def test_reset_skips_aligned_angles_and_always_sets_the_world(self):
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(return_value={}))
        session.game = Mock(return_value=game)
        session.run_console = Mock()
        session.console_on = Mock()
        session.put_player = Mock()
        session.menus = Mock(return_value=set())
        session.apply_session_inis = Mock()
        # Aligned heading and zero pitch: no setini and no setangle calls.
        session.player_snapshot = Mock(return_value={
            "equipment": [], "state": {}, "values": {"health": 100, "magicka": 100, "stamina": 100},
            "placement": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 1.57]},
        })
        home = {"position": [0.0, 0.0, 0.0], "heading": 1.57, "equipment": [], "values": {}}
        session.player_record = Mock(return_value={"magic": {"shout": "0:0"}})
        session.reset_player("", home)
        self.assertEqual(session.run_console.call_count, 0)
        # Off heading or missing rotation: setangle runs.
        session.player_snapshot.return_value["placement"]["rotation"] = [0.25, 0.0, 0.0]
        session.reset_player("", home)
        cmds = [c.args[0] for c in session.run_console.call_args_list]
        self.assertEqual(cmds, ["player.setangle z 90", "player.setangle x 0"])
        # The world is set every time: a status read just after a load is from before it.
        t = {"year": 201, "month": 7, "day": 17, "hour": 12.0, "scale": 20.0}
        session.game_state = Mock(return_value={"weather": 0x81A, "time": dict(t), "online": True})
        session.reset_world({"world": {"weather": 0x81A, "time": t}})
        self.assertEqual([c.args[1].split()[0:2] for c in session.console_on.call_args_list],
                         [["fw", "81A"], ["set", "gameyear"], ["set", "gamemonth"], ["set", "gameday"],
                          ["set", "gamehour"], ["set", "timescale"]])

    def test_incremental_replay_refusals_seek_and_rotation_fallback(self):
        from coop_harness.common import log_time
        with tempfile.TemporaryDirectory() as directory:
            paths = {game: Path(directory) / f"{game or 'host'}.log" for game in ("", "client")}
            self.session.plugin_log = lambda game: paths[game]
            old_line = "[2026-10-30 14:59:58.000] [debug] Copy FF001111 refused replayed action 1 'Old' (weapon state 0)\n"
            new_line = "[2026-10-30 15:00:00.000] [debug] Copy FF001234 refused replayed action 7F8E3 'IdleStopInstant' (weapon state 0)\n"
            paths[""].write_text(old_line)
            paths["client"].write_text(old_line)
            marks = self.session.replay_refusals_mark()
            with paths["client"].open("a") as fh:
                fh.write(new_line)
            # `since` earlier than both, yet old_line before mark offset is not re-read.
            line = self.session.replay_refusals_line(log_time("2026-10-30 14:59:00.000"), marks=marks)
            self.assertEqual(line, "client FF001234 IdleStopInstant x1")
            # Truncated / rotated file falls back to reading rotated logs.
            paths["client"].with_name("client.1.log").write_text(new_line)
            paths["client"].write_text("")
            line2 = self.session.replay_refusals_line(log_time("2026-10-30 14:59:00.000"), marks=marks)
            self.assertEqual(line2, "client FF001234 IdleStopInstant x1")

    def test_sample_worlds_concurrent_returns_expected_shape(self):
        self.session.world_state = Mock(side_effect=lambda inst: {1: {"id": 1, "inst": inst}})
        host, guest, host_again, guest_again = self.session.sample_worlds(idle_samples=1)
        self.assertEqual(host[1]["inst"], "")
        self.assertEqual(guest[1]["inst"], "client")
        self.assertEqual(len(host_again), 1)
        self.assertEqual(len(guest_again), 1)

    def test_graph_watch_pause_and_resume(self):
        ctx = self.session
        ctx.game("").read_status = Mock(return_value={"world": {}})
        ctx.game("client").read_status = Mock(return_value={"world": {}})
        watch = ctx.graph_watch_start(every=0.01, paused=True)
        try:
            time.sleep(0.03)
            self.assertEqual(watch["seen"], {})
            ctx.graph_watch_resume(watch)
            time.sleep(0.03)
            self.assertEqual(ctx.graph_watch_pause(watch), "")
        finally:
            self.assertEqual(ctx.graph_watch_stop(watch), "")


class SourceTags(unittest.TestCase):
    def test_a_file_takes_its_listing_else_its_pattern_else_its_deepest_folder(self):
        # SaveTransfer has its own tags even though it also matches *Save* inside join.
        for suffix in ("h", "cpp"):
            self.assertEqual(tags_for(f"Code/sync/join/SaveTransfer.{suffix}"),
                             {"join", "load", "network", "save", "steam"})
        self.assertEqual(tags_for("Code/sync/join/rules/SaveRequests.cpp"), {"join", "load", "save"})
        self.assertEqual(tags_for("Code/sync/combat/Brand_New.cpp"), {"combat"})
        self.assertIn("core", tags_for("Code/sync/game/Actors.cpp"))
        self.assertEqual(tags_for("Code/plugin/Ui/Deep/Er/New.cpp"), {"session", "ui"})
        self.assertEqual(tags_for("Code/plugin/Diagnostics/New.cpp"), set())  # no duo flow
        self.assertEqual(tags_for("Code/adapters/.clang-tidy"), set())
        self.assertEqual(tags_for("Code/tests/unit/combat/fight_tests.cpp"), set())
        self.assertEqual(tags_for("scripts/anything.py"), {"core"})
        self.assertIsNone(tags_for("Elsewhere/New.cpp"))

    def test_listings_still_match_sources_after_a_move(self):
        from fnmatch import fnmatchcase
        paths = [p.relative_to(ROOT) for p in (ROOT / "Code").rglob("*") if p.is_file()]
        paths.extend(p.relative_to(ROOT) for p in ROOT.glob("*.lua"))
        files = {p.as_posix() for p in paths}
        stems = {p.with_suffix("").as_posix() for p in paths}
        self.assertFalse(FILE_TAGS.keys() - files - stems)
        for folder in FOLDER_TAGS:
            self.assertTrue((ROOT / folder).is_dir(), folder)
        for pattern, _ in PATTERN_TAGS:
            self.assertTrue(any(fnmatchcase(path, pattern) for path in files), pattern)

    def test_a_features_files_select_its_flows(self):
        session = Session()
        self.addCleanup(session.close)
        session.validate_source_tags()
        for path, flow in (
            ("Code/sync/tools/rules/Developer.cpp", "native-tools"),
            ("Code/sync/travel/rules/Travel.h", "party-stacks-on-arrival"),
            ("Code/sync/holders/rules/Barter.cpp", "native-barter"),
            ("Code/sync/head_tracking/rules/Looks.cpp", "npc-looks-at-guest-talker"),
            ("Code/sync/party/rules/Rewards.cpp", "quest-gold-turn-in-guest"),
            ("Code/sync/game/Actors.cpp", "copy-poses-every-frame-guest"),
            ("Code/sync/game/Arrival.cpp", "quest-gold-turn-in-guest"),
            ("Code/sync/game/Justice.cpp", "guest-guard-arrest-fine"),
            ("Code/sync/game/Riding.cpp", "native-mounts"),
            ("Code/sync/game/Transfers.cpp", "alias-item-guest-drops"),
            ("Code/sync/game/Transfers.cpp", "native-physics"),
            ("Code/sync/game/Transfers.cpp", "dialogue-picker-gets-speech-experience"),
            ("Code/sync/game/Transfers.cpp", "native-barter"),
            ("Code/adapters/Actors/Outfit.cpp", "player-equipment-guest"),
            ("Code/adapters/Mounts/Bindings.cpp", "native-mounts"),
            ("Code/hooks/Intercepts/FormIds.cpp", "party-save"),
            ("Code/hooks/Intercepts/Pairs.cpp", "kill-moves-cross"),
            ("Code/hooks/Intercepts/Stealth.h", "guest-eye-is-hosts"),
            ("Code/encoding/Messages/SorceryMessages.h", "guest-summons-familiar"),
            ("Code/encoding/Values/GraphPlayback.h", "copy-poses-every-frame-guest"),
            ("Code/plugin/Play/Storage.cpp", "guest_keeps_own_state_on_reload"),
            ("Code/harness/TestHarness/Play/MenuProbe.cpp", "guest-journal-keeps-world-running"),
        ):
            with self.subTest(path):
                self.assertTrue((ROOT / path).is_file())
                # As in command_affected, core recommends a full run and selects no individual scenario.
                tags = tags_for(path) - {"core"}
                self.assertTrue(tags, "an empty filter would list every scenario")
                plan = session.scenario_plan([], ",".join(sorted(tags)))
                self.assertIn(flow, set(plan.selected) | {f.name for f in plan.separate})

    def test_affected_runs_only_targeted_flows_once_and_respects_fixture_and_account_limits(self):
        session = Session()
        self.addCleanup(session.close)
        args = argparse.Namespace(check=False, run=True, dry_run=True, files=[
            "Code/sync/game/Game.cpp", "Code/tests/games/anything.cpp", "docs/notes.md",
            "Code/sync/mounts/Mounts.cpp", "Code/hooks/Intercepts/Mounts.h", "Code/adapters/Steam/Steam.cpp",
        ])
        output = io.StringIO()
        with patch("coop_harness.runner.CLIENT_USER", ""), contextlib.redirect_stdout(output):
            session.command_affected(args)
        listed, dry_run = output.getvalue().split("Would run scenario --tag ")
        self.assertIn("core changed:", listed)
        self.assertNotIn("Code/tests/", listed)
        self.assertNotIn("docs/", listed)
        self.assertEqual(dry_run.splitlines()[0], "join,mounts,movement,steam")
        self.assertEqual(dry_run.splitlines().count("  two-players-race-for-horse"), 1)
        for excluded in ("native-mounts", "guest-horse-in-trap", "guest-joins-by-invite", "journey-first-session"):
            self.assertNotIn(excluded, dry_run)
