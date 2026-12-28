"""Exercise automatic launch, ownership, history and reporting without starting Skyrim."""
import argparse
from contextlib import ExitStack, redirect_stdout
from io import StringIO
import json
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import Mock, patch

from . import suite
from .errors import GameCrash, Inconclusive, TestFailure
from .offline import own_history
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
        for method in ("command_duo", "prepare_baseline", "run_flow", "stop_duo", "hold_duo_for", "duo_finish"):
            setattr(ctx, method, Mock())
        ctx.duo_lock = Mock(return_value=Mock(role="holder", **{"take_kept.return_value": False,
                                                                "park.return_value": False}))
        ctx.duo_games_running = Mock(return_value=False)
        for side, game in (("host", ctx.host), ("client", ctx.guest)):
            game.prefix, game.control = self.root / side, self.root / side / "control"
            game.my_games = game.prefix / "pfx/drive_c/Documents/My Games/Skyrim Special Edition"
            game.control.mkdir(parents=True)
            (game.my_games / "Saves").mkdir(parents=True)
            (game.my_games / "SKSE").mkdir(parents=True)
        ctx.git_head = Mock(return_value="main")
        own_history(self)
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
        # native-physics waited in the queue and failed on the crash of the run before it.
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

    def test_a_rounds_notes_reach_the_total_and_its_own_result(self):
        self.ctx.run_flow.return_value = self.result("take")
        self.ctx.run_flow.return_value.notes.append("2 compared loosely")
        self.loaded.return_value = self.result("placed")
        self.execute("run", "take")
        entry, = self.history()
        self.assertEqual(entry["notes"], ["take: 2 compared loosely"])
        self.assertEqual([row["notes"] for row in entry["rounds"]], [["2 compared loosely"], []])
        self.assertEqual(json.loads((Path(entry["rounds"][0]["evidence"]) / "result.json").read_text())["notes"],
                         ["2 compared loosely"])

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
        with self.assertRaises(SystemExit):
            self.execute("run", "vision")
        self.assertEqual(self.history()[0]["status"], "INCONCLUSIVE")
        self.assertIn("another command", self.history()[0]["result"])
        self.ctx.command_duo.assert_not_called()
        self.ctx.stop_duo.assert_not_called()

    def share(self, *names, **flow):
        """Baseline scenarios that can share a pair, the games' readings and the machine's."""
        for name in names:
            self.ctx.registry.add(name, ["items"], Mock(), **flow)
        self.ctx.run_flow.side_effect = lambda name, known, **_: self.result(name)
        self.ctx.game_process = Mock(side_effect=lambda name: {"": 11, "client": 22}[name])
        self.memory = [2 << 30]
        self.ctx.process_memory = Mock(side_effect=lambda pid: {"rss_bytes": self.memory[0], "swap_bytes": 0,
                                                                 "virtual_bytes": 20 << 30})
        self.ctx.duo_lock.return_value.status.return_value = {"queue": []}
        self.ctx.prepare_baseline.return_value = set()
        self.ctx.restore_baseline = Mock(return_value=({}, "baseline save loaded"))
        self.machine = {"mem_available_kb": 9 << 20, "memory_pressure": {"some": {"avg10": 0.0}}}
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch("coop_harness.suite.machine_reading", side_effect=lambda: self.machine))

    def test_consecutive_baseline_scenarios_share_one_boot(self):
        self.share("a", "b", "c")
        events = []
        for method in ("hold_duo_for", "command_duo", "stop_duo", "duo_finish", "run_flow"):
            getattr(self.ctx, method).side_effect = (
                lambda name, known, name_=method, **_: events.append(name_) or self.result(name)) \
                if method == "run_flow" else (lambda *_, name_=method: events.append(name_))
        self.execute("run", "a", "b", "c", "--shuffle", "--seed", "1")
        self.assertEqual(events, ["hold_duo_for", "command_duo", "run_flow", "run_flow", "run_flow", "stop_duo",
                                  "duo_finish"])
        self.assertEqual([c.kwargs["first"] for c in self.ctx.run_flow.call_args_list], [True, False, False])
        rows = self.history()
        self.assertEqual([row["pair_use"] for row in rows], [1, 2, 3])
        self.assertTrue(all(row["passed"] and row["gate_eligible"] and row["shuffled"] for row in rows))
        self.assertEqual(rows[0]["pair"]["settled"]["games"]["host"]["rss_bytes"], 2 << 30)
        self.assertEqual(rows[1]["pair"]["after"]["machine"], self.machine)
        self.assertEqual([row["pair"]["next"]["action"] for row in rows],
                         ["next flow on this pair"] * 2 + ["stop the pair"])
        self.assertIn("pair use 2, then next flow on this pair", self.output.getvalue())

    def test_other_fixtures_and_boot_arguments_start_fresh_pairs(self):
        self.share("a", "b")
        self.share("inn", cell="SleepingGiantInn01")
        self.execute("run", "a", "take", "b", "inn")
        self.assertEqual(self.ctx.command_duo.call_count, 5)  # a, take's two launches, b, inn
        self.assertEqual([row.get("pair_use") for row in self.history()], [1, 1, 1, 1])

    def test_growth_beyond_the_limit_boots_a_fresh_pair(self):
        from .pair_reuse import GROWTH_BYTES
        self.share("a", "b", "c")
        self.ctx.run_flow.side_effect = lambda name, known, **_: (
            self.memory.__setitem__(0, self.memory[0] + GROWTH_BYTES + 1) or self.result(name))
        self.execute("run", "a", "b", "c")
        self.assertEqual(self.ctx.command_duo.call_count, 3)
        rows = self.history()
        self.assertEqual([row["pair_use"] for row in rows], [1, 1, 1])
        self.assertIn("client grew 1.00 GiB", rows[0]["pair"]["next"]["reason"])
        self.assertEqual(self.ctx.stop_duo.call_count, 3)
        self.assertEqual(self.ctx.duo_finish.call_count, 3)

    def test_the_flow_cap_and_low_memory_end_a_pair(self):
        from .pair_reuse import FLOWS_PER_PAIR
        self.share("a")
        self.execute("run", "a", "--repeat", str(FLOWS_PER_PAIR + 1))
        self.assertEqual([row["pair_use"] for row in self.history()], [*range(1, FLOWS_PER_PAIR + 1), 1])
        self.machine = {"mem_available_kb": 1 << 20}
        self.execute("run", "a", "--repeat", "2")
        self.assertEqual([row["pair_use"] for row in self.history()[-2:]], [1, 1])
        self.assertIn("available", self.history()[-2]["pair"]["next"]["reason"])

    def test_a_dirty_flow_is_restored_by_load_or_ends_the_pair(self):
        self.share("a", "b", "c")
        dirty = self.result("a")
        dirty.restored = False
        self.ctx.run_flow.side_effect = lambda name, known, **_: dirty if name == "a" else self.result(name)
        self.ctx.restore_baseline.side_effect = [({"x": {"y": "1 vs 2"}}, "baseline save loaded")]
        self.execute("run", "a", "b", "c")
        self.ctx.restore_baseline.assert_called_once_with(set(), reboot=False)
        self.assertEqual(self.ctx.run_flow.call_args_list[1].args[1], {("x", "y")})
        rows = self.history()
        self.assertEqual([row["pair_use"] for row in rows], [1, 2, 3])
        self.assertFalse(rows[0]["restored"])  # its own cleanup failed: no credit, as before
        self.assertEqual(rows[0]["pair"]["restored"]["how"], "baseline save loaded")
        self.ctx.restore_baseline.side_effect = [(None, "loading the baseline save failed: timeout")]
        self.execute("run", "a", "b")
        self.assertEqual([row["pair_use"] for row in self.history()[-2:]], [1, 1])
        self.assertIn("timeout", self.history()[-2]["pair"]["next"]["reason"])

    def test_a_crash_or_an_unreadable_game_ends_the_pair(self):
        self.share("a", "b")
        self.ctx.run_flow.side_effect = lambda name, known, **_: self.result(name, ("action", GameCrash("gone")))
        with self.assertRaises(SystemExit):
            self.execute("run", "a", "b")
        self.assertEqual(self.ctx.command_duo.call_count, 2)
        self.ctx.run_flow.side_effect = lambda name, known, **_: self.result(name)
        self.ctx.game_process.side_effect = TestFailure("no running SkyrimSE.exe")
        self.execute("run", "a", "b")
        self.assertEqual(self.ctx.command_duo.call_count, 4)
        self.assertIn("unreadable", self.history()[-2]["pair"]["next"]["reason"])

    def test_a_waiting_checkout_gets_the_duo_at_the_cap(self):
        self.share("a", "b")
        with patch("coop_harness.suite.waited_minutes", return_value=15.0) as waited:
            self.execute("run", "a", "b")
        self.assertEqual(waited.call_args.args[1], [])  # the queue as duo_lock.status reads it
        self.assertEqual(self.ctx.hold_duo_for.call_count, 2)
        self.assertIn("others waiting", self.history()[0]["pair"]["next"]["reason"])

    def test_a_boot_failure_or_an_interrupt_still_stops_the_pair(self):
        self.share("a", "b")
        self.ctx.prepare_baseline.side_effect = [Inconclusive("off the baseline"), set()]
        with self.assertRaises(SystemExit):
            self.execute("run", "a", "b")
        first, second = self.history()
        self.assertEqual((first["status"], first["pair_use"]), ("INCONCLUSIVE", 1))
        self.assertTrue(second["passed"])
        self.assertEqual(self.ctx.stop_duo.call_count, 2)
        self.ctx.prepare_baseline.side_effect = None
        self.ctx.run_flow.side_effect = lambda name, known, **_: self.result(name) if name == "a" else \
            (_ for _ in ()).throw(KeyboardInterrupt())
        with self.assertRaises(KeyboardInterrupt):
            self.execute("run", "a", "b")
        self.assertEqual(self.ctx.stop_duo.call_count, 3)
        self.assertEqual(self.ctx.duo_finish.call_count, 3)

    def test_queue_time_is_not_the_first_scenarios(self):
        self.share("a", "b")
        now = [0.0]
        self.ctx.hold_duo_for.side_effect = lambda *_: now.__setitem__(0, now[0] + 600)  # waiting in the duo's queue
        with patch.object(suite.time, "monotonic", side_effect=lambda: now[0]):
            self.execute("run", "a", "b")
        self.assertLess(self.history()[0]["seconds"], 600)

    def keeping(self):
        """A lock whose keeper takes a parked pair, the running games' boot record and fixed sources."""
        lock = self.ctx.duo_lock.return_value
        lock.park.return_value = True
        (self.ctx.host.control / "boot.json").write_text(json.dumps({"started": 123.0}))
        stack = ExitStack()
        self.addCleanup(stack.close)
        self.sources = {"build/SkyrimCoop.dll": "1"}
        stack.enter_context(patch("coop_harness.suite.source_hashes", side_effect=lambda: dict(self.sources)))
        return lock

    def kept(self):
        return json.loads((self.ctx.host.control / "kept-pair.json").read_text())

    def next_run(self, lock):
        """The checkout's next run joins the keeper's hold and takes it over."""
        lock.role = "joined"
        lock.take_kept.side_effect = lambda **_: setattr(lock, "role", "holder") or True
        self.ctx.command_duo.reset_mock()
        self.ctx.stop_duo.reset_mock()
        self.ctx.run_flow.reset_mock()

    def test_a_run_keeps_its_pair_and_the_next_run_adopts_it(self):
        self.share("a", "b", "c", "d")
        lock = self.keeping()
        self.execute("run", "a", "b")
        self.ctx.stop_duo.assert_not_called()
        self.ctx.duo_finish.assert_not_called()
        lock.mark_kept.assert_called_once()
        self.assertEqual(self.history()[-1]["pair"]["next"]["action"], "keep the pair for the next run")
        record = self.kept()
        self.assertEqual((record["uses"], record["boot_started"], record["sources"]), (2, 123.0, self.sources))
        self.next_run(lock)
        self.memory[0] += 1 << 28
        self.execute("run", "c", "d")
        self.ctx.command_duo.assert_not_called()
        self.ctx.stop_duo.assert_not_called()
        self.assertEqual([c.kwargs["first"] for c in self.ctx.run_flow.call_args_list], [False, False])
        rows = self.history()
        self.assertEqual([row["pair_use"] for row in rows], [1, 2, 3, 4])
        self.assertEqual(len({row["pair"]["id"] for row in rows}), 1)
        self.assertTrue(rows[2]["pair"]["adopted"])
        self.assertIn("host +0.25 GiB", rows[3]["pair"]["next"]["reason"])  # growth from the first settle
        self.assertEqual(self.kept()["uses"], 4)

    def test_an_interrupt_while_a_kept_pair_is_adopted_stops_its_games(self):
        self.share("a", "b")
        lock = self.keeping()
        self.execute("run", "a")
        self.next_run(lock)
        self.ctx.prepare_baseline.side_effect = KeyboardInterrupt
        with self.assertRaises(KeyboardInterrupt):
            self.execute("run", "b")
        self.ctx.stop_duo.assert_called_once()

    def test_a_changed_build_other_arguments_or_a_full_pair_boot_fresh(self):
        from .pair_reuse import FLOWS_PER_PAIR
        self.share("a", "b")
        self.share("inn", cell="SleepingGiantInn01")
        lock = self.keeping()
        for change, names in [(lambda: self.sources.update({"build/SkyrimCoop.dll": "2"}), ["a"]),
                              (lambda: None, ["inn"]),
                              (lambda: self.ctx.host.control.joinpath("kept-pair.json").write_text(
                                  json.dumps({**self.kept(), "uses": FLOWS_PER_PAIR})), ["a"])]:
            with self.subTest(names=names):
                lock.role = "holder"
                self.execute("run", "a")
                self.next_run(lock)
                change()
                self.execute("run", *names)
                self.ctx.stop_duo.assert_called_once()  # the kept pair, before booting
                self.ctx.command_duo.assert_called_once()
                self.assertEqual(self.history()[-1]["pair_use"], 1)

    def test_a_kept_pair_off_the_baseline_is_loaded_back_or_not_adopted(self):
        self.share("a", "b")
        lock = self.keeping()
        self.execute("run", "a")
        self.next_run(lock)
        self.ctx.prepare_baseline.side_effect = Inconclusive("off the baseline")
        self.ctx.restore_baseline.return_value = ({}, "baseline save loaded")
        self.execute("run", "b")
        self.ctx.command_duo.assert_not_called()
        self.assertEqual(self.history()[-1]["pair_use"], 2)
        lock.role = "holder"
        self.ctx.prepare_baseline.side_effect = None
        self.execute("run", "a")
        self.next_run(lock)
        self.ctx.prepare_baseline.side_effect = [Inconclusive("off the baseline"), set()]
        self.ctx.restore_baseline.return_value = (None, "loading the baseline save failed: timeout")
        self.execute("run", "b")
        self.ctx.stop_duo.assert_called_once()
        self.ctx.command_duo.assert_called_once()

    def test_a_kept_pair_whose_loose_items_moved_since_is_not_adopted(self):
        self.share("a", "b")
        lock = self.keeping()
        cup, dust = ("2D4E3 (MISC 12FDF)", "position"), ("F0957 (MSTT 1ED66)", "pose")
        self.ctx.prepare_baseline.return_value = {cup}
        self.execute("run", "a")
        self.next_run(lock)
        self.ctx.prepare_baseline.side_effect = [{cup, dust}]
        self.execute("run", "b")
        self.ctx.command_duo.assert_not_called()
        self.next_run(lock)
        self.ctx.prepare_baseline.side_effect = [{cup, ("32AFE (MISC 319E5)", "position")}, {cup}]
        self.execute("run", "a")
        self.ctx.command_duo.assert_called_once()

    def test_no_pair_is_kept_while_someone_waits_and_other_fixtures_stop_a_kept_one(self):
        self.share("a")
        lock = self.keeping()
        lock.status.return_value = {"queue": [{"since": time.time()}]}
        self.execute("run", "a")
        lock.park.assert_not_called()
        self.assertIn("someone is waiting", self.history()[-1]["pair"]["next"]["reason"])
        self.ctx.stop_duo.assert_called_once()
        lock.status.return_value = {"queue": []}
        self.execute("run", "a")
        self.next_run(lock)
        self.execute("run", "take")  # main and a loaded round: fresh pairs, the kept one stopped first
        self.assertEqual(self.ctx.stop_duo.call_count, 3)
        self.assertEqual(self.ctx.command_duo.call_count, 2)
        self.assertFalse((self.ctx.host.control / "kept-pair.json").exists())

    def test_an_existing_pair_is_never_taken_over(self):
        self.ctx.duo_games_running.return_value = True
        with self.assertRaises(SystemExit):
            self.execute("run", "vision")
        self.assertEqual(self.history()[0]["status"], "INCONCLUSIVE")
        self.ctx.command_duo.assert_not_called()
        self.ctx.stop_duo.assert_not_called()


class PairGuards(unittest.TestCase):
    """pair_reuse.decide: whether the next scenario may play on the running pair."""

    def setUp(self):
        from . import pair_reuse
        self.guards = pair_reuse
        self.gib = pair_reuse.GIB
        self.reference = {"host": self.game(1, 2.2), "client": self.game(2, 2.3)}
        self.machine = {"mem_available_kb": 9 << 20, "memory_pressure": {"some": {"avg10": 0.5}}}

    def game(self, pid, gib, swap=0.0):
        return {"pid": pid, "rss_bytes": int(gib * self.gib), "swap_bytes": int(swap * self.gib), "virtual_bytes": 0}

    def decide(self, uses=1, games=None, machine=None, waited=None):
        games = games or dict(self.reference)
        return self.guards.decide(uses=uses, reference=self.guards.rebase(self.reference, games), games=games,
                                  machine=self.machine if machine is None else machine, waited_minutes=waited)

    def test_a_quiet_pair_goes_on_until_the_flow_cap(self):
        decision = self.decide(uses=3)
        self.assertTrue(decision.go)
        self.assertEqual(decision.reason, "flow 4 of at most 10; client +0.00 GiB, host +0.00 GiB")
        self.assertFalse(self.decide(uses=self.guards.FLOWS_PER_PAIR).go)
        self.assertTrue(self.decide(machine={}).go)  # a system without the files: the other guards still hold

    def test_growth_counts_swap_and_a_restarted_game_starts_over(self):
        limit = self.guards.GROWTH_BYTES / self.gib
        within = {"host": self.game(1, 2.2 + limit / 2, swap=limit / 4), "client": self.reference["client"]}
        self.assertTrue(self.decide(games=within).go)
        over = {**within, "host": self.game(1, 2.2 + limit / 2, swap=limit)}
        decision = self.decide(games=over)
        self.assertFalse(decision.go)
        self.assertIn("host grew 1.50 GiB", decision.reason)
        restarted = {**over, "host": self.game(9, 2.2 + 2 * limit)}  # a new process: its own reading counts
        self.assertTrue(self.decide(games=restarted).go)

    def test_the_machine_and_the_queue_end_the_pair(self):
        low = {**self.machine, "mem_available_kb": (1 << 20) + 5}
        self.assertIn("1.0 GiB available", self.decide(machine=low).reason)
        pressed = {**self.machine, "memory_pressure": {"some": {"avg10": 12.5}}}
        self.assertIn("pressure some avg10 12.5%", self.decide(machine=pressed).reason)
        self.assertTrue(self.decide(waited=14.9).go)
        self.assertIn("others waiting", self.decide(waited=15.0).reason)
        unreadable = {"host": {"unavailable": "no running SkyrimSE.exe"}, "client": self.reference["client"]}
        self.assertIn("host's memory unreadable: no running", self.decide(games=unreadable).reason)

    def test_waiting_counts_from_the_later_of_the_hold_and_the_waiter(self):
        from .duo_lock import waited_minutes
        self.assertIsNone(waited_minutes(100, []))
        self.assertEqual(waited_minutes(100, [{"since": 400}, {"since": 50}], now=1000), 10)
        self.assertEqual(waited_minutes(700, [{"since": 400}], now=1000), 5)
