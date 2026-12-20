"""Exercise automatic launch, ownership, history and reporting without starting Skyrim."""
import argparse
from contextlib import ExitStack, redirect_stdout
from io import StringIO
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from . import suite
from .errors import GameCrash, Inconclusive, TestFailure
from .registry import Registry, Round
from .reporting import FlowResult
from .session import Session


class Registration(unittest.TestCase):
    def test_a_duplicate_round_does_not_leave_a_partial_scenario(self):
        registry = Registry()
        registry.add("other", (), Mock())
        for name in ("other", "trip", "out"):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "duplicate round"):
                registry.add("trip", (), Mock(), rounds=(Round("out", Mock(), "loaded"), Round(name, Mock(), "scene")))
            self.assertEqual(list(registry), ["other"])
            self.assertEqual(list(registry.launches), ["other"])

    def test_rounds_supplied_once_still_launch(self):
        registry = Registry()
        trip = Round("trip", Mock(), "scene")
        registry.add("out", (), Mock(), rounds=iter([trip]))
        self.assertEqual(registry["out"].rounds, (trip,))
        self.assertIs(registry.launches["trip"].run, trip.run)


class Suite(unittest.TestCase):
    def setUp(self):
        parser = argparse.ArgumentParser()
        suite.add_commands(parser.add_subparsers(dest="command"))
        self.parse = parser.parse_args
        self.ctx = ctx = Session()
        self.addCleanup(ctx.close)
        stack = ExitStack()
        self.addCleanup(stack.close)
        self.output = StringIO()
        stack.enter_context(redirect_stdout(self.output))
        self.root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        stack.enter_context(patch("coop_harness.runtime.TEST_HOME", self.root))
        self.loaded = stack.enter_context(patch("coop_harness.suite.loaded_result"))
        ctx.registry = Registry()
        placed = Round("placed", Mock(), "loaded", cell="FortGreenwall01")
        ctx.registry.add("take", ["gate"], Mock(), doc="A pickup", feature="items", rounds=(placed,))
        ctx.registry.add("vision", ["late-save"], Mock(), doc="A story", feature="world", save="LateSave")
        for method in ("command_duo", "prepare_baseline", "run_flow", "stop_duo", "hold_duo_for", "duo_finish",
                       "fold_local_history"):
            setattr(ctx, method, Mock())
        ctx.duo_lock = Mock(return_value=Mock(role="holder"))
        ctx.duo_games_running = Mock(return_value=False)
        for side, game in (("host", ctx.host), ("client", ctx.guest)):
            game.prefix = self.root / side
            game.my_games = game.prefix / "pfx/drive_c/Documents/My Games/Skyrim Special Edition"
            (game.my_games / "Saves").mkdir(parents=True)
            (game.my_games / "SKSE").mkdir(parents=True)
        ctx.git_head = Mock(return_value="main")
        ctx.history_path = Mock(return_value=self.root / "history.jsonl")
        ctx.run_flow.return_value = self.result("take")
        self.loaded.return_value = self.result("placed")

    def result(self, name, *failures):
        return FlowResult(name, 1, list(failures), True, {}, directory=self.ctx.new_run_dir(name),
                          commit="abc", harness_commit="abc", launch_dirty=False, harness_dirty=False)

    def execute(self, *arguments):
        suite.execute(self.ctx, self.parse(arguments))

    def history(self):
        return [json.loads(line) for line in self.ctx.history_path().read_text().splitlines()]

    def test_list_plan_and_offline_leave_the_duo_free(self):
        self.execute("list", "--tag", "items")
        self.assertNotIn("vision", self.output.getvalue())
        self.execute("run", "--tag", "gate", "--dry-run")
        self.execute("run", "vision", "--dry-run")
        self.assertIn("--load-only --keep-running --cell FortGreenwall01", self.output.getvalue())
        self.assertIn("--save LateSave", self.output.getvalue())
        with patch.object(suite, "offline") as offline:
            self.execute("run", "take", "--offline")
            offline.assert_called_once_with([self.ctx.registry["take"]])
        for args in [(), ("typo",), ("--tag", "typo"), ("take", "--tag", "world"), ("--tag", "")]:
            with self.assertRaises(TestFailure):
                self.execute("run", *args)
        self.ctx.hold_duo_for.assert_not_called()
        self.ctx.command_duo.assert_not_called()
        self.ctx.stop_duo.assert_not_called()

    def test_a_crash_of_another_run_while_this_one_queues_is_not_its_own(self):
        # 20261220-120114: native-physics waited in the queue and failed on the crash of the run before it.
        own, other = Path("crash-2026-12-20-12-00-00.log"), Path("crash-2026-12-20-12-05-59.log")
        logs = {"": [], "client": [own]}  # own: as the scenario before this one shut down
        self.ctx.crash_logs = lambda name: list(logs[name])
        lock = self.ctx.duo_lock.return_value
        lock.acquire.side_effect = lambda *_, **__: logs["client"].append(other) or "holder"
        with patch("coop_harness.commands.signal.signal"):
            type(self.ctx).hold_duo_for(self.ctx, argparse.Namespace(command="run"))
        lock.acquire.assert_called_once()
        self.assertIn(other, self.ctx.KNOWN_CRASHES["client"])
        self.assertNotIn(own, self.ctx.KNOWN_CRASHES["client"])

    def test_complete_run_credits_one_shuffled_verdict_for_two_fixtures(self):
        events = []
        for method in ("hold_duo_for", "command_duo", "stop_duo", "duo_finish"):
            getattr(self.ctx, method).side_effect = lambda *_, name=method: events.append(name)
        self.execute("run", "take", "--shuffle", "--seed", "0")
        self.assertEqual(events, ["hold_duo_for", "command_duo", "stop_duo", "duo_finish"] * 2)
        ordinary, placed = [call.args[0] for call in self.ctx.command_duo.call_args_list]
        self.assertFalse(ordinary.load_only)
        self.assertTrue(placed.load_only)
        self.assertEqual(placed.cell, "FortGreenwall01")
        self.assertEqual(self.ctx.stop_duo.call_count, 2)
        entry, = self.history()
        self.assertTrue(entry["passed"] and entry["gate_eligible"] and entry["shuffled"])
        self.assertEqual([r["name"] for r in entry["rounds"]], ["take", "placed"])
        for row in entry["rounds"]:
            evidence = Path(row["evidence"]) / "result.json"
            self.assertEqual(json.loads(evidence.read_text())["verdict"], "PASS")

    def test_failure_beats_a_missing_round_and_mixed_revisions_cannot_qualify(self):
        self.ctx.run_flow.return_value = self.result("take", ("action", TestFailure("drop missing")))
        self.loaded.return_value = self.result("placed", ("action", Inconclusive("unreadable")))
        self.loaded.return_value.commit = "def"
        with self.assertRaises(SystemExit):
            self.execute("run", "take", "--shuffle")
        entry, = self.history()
        self.assertEqual(entry["verdict"], "FAIL")
        self.assertFalse(entry["gate_eligible"])
        self.assertEqual(self.ctx.stop_duo.call_count, 2)
        self.assertIn("drop missing", self.output.getvalue())

    def test_partial_manual_round_never_credits_the_canonical_name(self):
        self.ctx.record_flow_history(self.result("take"), shuffled=True)
        self.assertEqual(self.history()[0]["name"], "take/main")

    def test_setup_crash_and_harness_error_are_distinct_and_always_stop(self):
        for error, status in [(TestFailure("save missing"), "INCONCLUSIVE"), (GameCrash("crash"), "FAIL"),
                              (ValueError("bad field"), "ERROR")]:
            with self.subTest(status=status):
                self.ctx.command_duo.side_effect = error
                with self.assertRaises(SystemExit):
                    self.execute("run", "vision")
                self.assertEqual(self.history()[-1]["status"], status)
        self.assertEqual(self.ctx.stop_duo.call_count, 3)
        self.ctx.run_flow.assert_not_called()

    def test_failed_shutdown_keeps_the_error_and_prevents_the_next_launch(self):
        self.ctx.stop_duo.side_effect = RuntimeError("guest still running")
        with self.assertRaises(SystemExit):
            self.execute("run", "take", "--shuffle", "--repeat", "2")
        self.ctx.command_duo.assert_called_once()
        self.ctx.duo_finish.assert_called_once()
        self.loaded.assert_not_called()
        row, = self.history()
        self.assertEqual(row["status"], "ERROR")
        self.assertFalse(row["gate_eligible"])
        self.assertEqual([entry["name"] for entry in row["rounds"]], ["take"])
        self.assertIn("guest still running", row["result"])

    def test_missing_account_is_reported_without_reserving_a_pair(self):
        self.ctx.registry.add("invite", ["two-accounts"], Mock())
        with patch.object(suite, "CLIENT_USER", ""), self.assertRaises(SystemExit):
            self.execute("run", "invite")
        self.assertEqual(self.history()[0]["status"], "INCONCLUSIVE")
        self.ctx.hold_duo_for.assert_not_called()
        self.ctx.command_duo.assert_not_called()

    def test_a_failed_host_stop_does_not_skip_the_guest(self):
        from .commands import Commands
        ctx = self.ctx
        for failure in (False, RuntimeError("host did not exit")):
            ctx.stop_game = Mock(side_effect=[failure, True])
            with self.assertRaisesRegex(TestFailure, "host"):
                Commands.stop_duo(ctx)
            self.assertEqual([c.kwargs["_game"] for c in ctx.stop_game.call_args_list], [ctx.host, ctx.guest])

    def test_a_joined_command_cannot_take_an_existing_reservation(self):
        self.ctx.duo_lock.return_value.role = "joined"
        with self.assertRaisesRegex(Inconclusive, "another command"):
            self.execute("run", "take")
        self.ctx.command_duo.assert_not_called()
        self.ctx.stop_duo.assert_not_called()

    def test_an_existing_pair_is_never_taken_over(self):
        self.ctx.duo_games_running.return_value = True
        with self.assertRaises(Inconclusive):
            self.execute("run", "take")
        self.ctx.command_duo.assert_not_called()
        self.ctx.stop_duo.assert_not_called()
