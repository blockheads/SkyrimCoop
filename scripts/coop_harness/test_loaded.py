"""Fresh-world runs keep the same evidence as baseline scenarios without resetting a fixture."""
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from .errors import Inconclusive, TestFailure, cleanup
from .registry import Registry
from .reporting import deployed_hashes
from .actions import carry
from .offline import own_history
from .session import Session
from .test_late_reveals import reveal
from .test_lock_orders import LIVE, ORDER, OURS, SITES, status


class LoadedRun(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        ctx = self.ctx = Session()
        self.addCleanup(ctx.close)
        self.action = Mock()
        ctx.registry.add("observe", {"test"}, self.action, fixture="loaded", cell="Riverwood")
        self.args = SimpleNamespace(hold=0, names=["observe"], tag=None, repeat=1)
        ctx.new_run_dir = Mock(return_value=self.folder)
        own_history(self)
        ctx.git_head = Mock(return_value="branch")
        ctx.known_lock_patterns = Mock(return_value=set())
        ctx.game_process = Mock(return_value=22)
        ctx.game_exited = Mock(return_value=False)
        ctx.crash_logs = Mock(return_value=[])
        ctx.crash_report = Mock(return_value="new crash")
        ctx.collect_logs = Mock()
        ctx.settle_baseline = Mock(side_effect=AssertionError("no baseline"))
        ctx.trail_marks = Mock(return_value={})
        ctx.failure_digest = Mock(return_value="A and B")
        ctx.observe = Mock()
        for game in ctx.games:
            game.install = self.folder
            game.control = self.folder / (game.name or "host")
            game.control.mkdir()
            game.rpc = Mock(return_value=self.sample())
        self.dll = self.folder / "Data/SKSE/Plugins/SkyrimCoop.dll"
        self.dll.parent.mkdir(parents=True)
        self.dll.write_bytes(b"running")
        self.boot = dict(cell="Riverwood", load_only=True, revision="abcdef123456", dll_sha256=deployed_hashes(self.folder), processes={"": 22, "client": 22},
                         prior_crashes={"": [], "client": ["crash-before.log"]})
        (ctx.host.control / "boot.json").write_text(json.dumps(self.boot))

    @staticmethod
    def sample(*locks, **changes):
        return {**status(*locks), "ok": True, "copy_waits": {"late": []}, "unverified_callers": 0, **changes}

    def history(self):
        return json.loads(self.ctx.history_path().read_text())

    def read(self, name="result.json"):
        return json.loads((self.folder / name).read_text())

    def test_loaded_writes_one_result_and_history_including_launch_and_startup_locks(self):
        ctx = self.ctx
        ctx.host.rpc.return_value = self.sample(ORDER)
        ctx.guest.rpc.return_value = self.sample(OURS)
        ctx.known_lock_patterns.return_value = {SITES}
        ctx.command_scenario(self.args)
        self.action.assert_called_once_with(ctx)
        self.assertEqual(self.read()["verdict"], "PASS")
        self.assertEqual(self.read("boot.json"), self.boot)
        row = self.history()
        self.assertEqual(self.read(), row)
        self.assertNotIn("restored", row)
        self.assertEqual(row["fixture"], "loaded")
        self.assertTrue(row["passed"])
        self.assertFalse(row["shuffled"])
        self.assertEqual(row["commit"], "abcdef123456")
        events = [c.args[0] for c in ctx.observe.call_args_list]
        self.assertEqual((events[0], events[-1]), ("start", "result"))
        self.assertIn("phase", events)
        self.assertEqual(ctx.collect_logs.call_count, 2)
        self.assertFalse(ctx.STATUS_AT_FAILURE)
        self.assertIsNone(ctx.phase)

    def test_retain_original_failure_status_when_a_native_check_also_fails(self):
        ctx = self.ctx
        def lose_copy(session):
            error = session.failure("driver missing")
            session.guest.rpc.return_value = self.sample(copy_waits={"late": [reveal(1, copy, "state") for copy in range(7, 18)]})
            raise error
        self.action.side_effect = lose_copy
        with self.assertRaisesRegex(TestFailure, "driver missing"):
            ctx.command_scenario(self.args)
        failure = self.read("at-failure.json")
        self.assertEqual(failure["phase"], "action")
        self.assertEqual(failure["status"]["client"]["copy_waits"]["late"], [])
        row = self.history()
        self.assertEqual(row["verdict"], "FAIL")
        self.assertIn("revealed 11 late", row["result"])
        self.assertIn("driver missing", row["result"])
        self.assertEqual(ctx.collect_logs.call_count, 2)

    def test_live_overlap_fails_even_when_action_could_not_be_measured(self):
        self.ctx.known_lock_patterns.return_value = {SITES}
        self.ctx.guest.rpc.return_value = self.sample(LIVE)
        self.action.side_effect = Inconclusive("wrong cell")
        with self.assertRaisesRegex(TestFailure, "overlapped live"):
            self.ctx.command_scenario(self.args)
        self.assertEqual(self.read()["verdict"], "FAIL")
        self.assertIn("wrong cell", self.read()["result"])

    def test_failed_lock_hook_installation_is_not_a_gap_in_the_recording(self):
        self.ctx.guest.rpc.return_value = {**self.sample(), **status(enabled=False)}
        with self.assertRaisesRegex(TestFailure, "client.*lock tracker unavailable"):
            self.ctx.command_scenario(self.args)
        self.assertEqual(self.read()["verdict"], "FAIL")

    def test_both_cleanup_failures_keep_their_own_phase_and_override_incomplete_evidence(self):
        def interrupted(ctx):
            try:
                raise Inconclusive("no reading")
            finally:
                with cleanup(ctx):
                    raise OSError("drive full")
                with cleanup(ctx):
                    raise TestFailure("barter still open")

        self.action.side_effect = interrupted
        with self.assertRaisesRegex(TestFailure, "no reading.*drive full.*barter still open"):
            self.ctx.command_scenario(self.args)
        self.assertEqual(self.read()["verdict"], "FAIL")
        self.assertIn("cleanup: barter still open", self.read()["result"])

    def test_missing_copy_counters_cannot_pass(self):
        self.ctx.guest.rpc.return_value = self.sample(copy_waits={})
        with self.assertRaisesRegex(Inconclusive, "missing the late copies"):
            self.ctx.command_scenario(self.args)
        self.assertFalse(self.history()["passed"])

    def test_crash_between_launch_and_scenario_is_not_an_old_crash(self):
        ctx = self.ctx
        prior, crash = self.folder / "crash-before.log", self.folder / "crash-new.log"
        prior.write_text("old")
        crash.write_text("new")
        ctx.crash_logs.side_effect = lambda name: [prior, crash] if name else []
        ctx.KNOWN_CRASHES = {"": set(), "client": {prior, crash}}
        with self.assertRaisesRegex(TestFailure, "crash-new"):
            ctx.command_scenario(self.args)
        self.assertEqual(self.read()["verdict"], "FAIL")
        self.action.assert_not_called()
        ctx.crash_report.assert_called_once_with("client", crash)
        self.assertFalse((self.folder / "guest-crash-before.log").exists())
        self.assertEqual((self.folder / "guest-crash-new.log").read_text(), "new")
        self.assertEqual((self.folder / "guest-crash-new.report.txt").read_text(), "new crash")

    def test_early_crash_detection_does_not_discard_either_games_report(self):
        ctx = self.ctx
        def both_crash(session):
            def crashes(name):
                return [session.game(name).control / "crash-same.log"]
            for game in session.games:
                crashes(game.name)[0].write_text(game.name or "host")
            ctx.crash_logs.side_effect = crashes
            session.check_for_crash()
        self.action.side_effect = both_crash
        with self.assertRaisesRegex(TestFailure, "crash-same"):
            ctx.command_scenario(self.args)
        self.assertEqual((self.folder / "host-crash-same.log").read_text(), "host")
        self.assertEqual((self.folder / "guest-crash-same.log").read_text(), "client")
        self.assertEqual(self.read()["verdict"], "FAIL")

    def test_missing_review_keeps_original_result_and_never_passes(self):
        ctx = self.ctx
        self.args.review = True
        with patch("coop_harness.video.start_video", side_effect=OSError("no ffmpeg")):
            with self.assertRaisesRegex(Inconclusive, "no ffmpeg"):
                ctx.command_scenario(self.args)
        self.action.assert_not_called()
        self.assertNotIn("scenario", self.read("host/boot.json"))
        self.assertEqual(ctx.collect_logs.call_count, 2)
        self.assertEqual(self.read()["verdict"], "INCONCLUSIVE")
        self.assertFalse(self.history()["passed"])

    def test_launch_preconditions_do_not_consume_the_pair(self):
        path = self.ctx.host.control / "boot.json"
        for change, reason in ((dict(cell="QASmoke"), "Riverwood"), (dict(load_only=False), "load-only")):
            with self.subTest(reason=reason):
                launch = self.boot | change
                path.write_text(json.dumps(launch))
                with self.assertRaisesRegex(Inconclusive, reason):
                    self.ctx.command_scenario(self.args)
                self.assertEqual(self.read("host/boot.json"), launch)
                self.action.assert_not_called()
        path.write_text(json.dumps(self.boot | dict(cell="riverwood")))
        self.ctx.command_scenario(self.args)
        self.assertEqual(self.read("host/boot.json")["scenario"], "observe")
        self.action.assert_called_once()

    def test_a_placed_pickup_can_repeat_only_after_another_placed_pickup(self):
        ctx = self.ctx
        ctx.registry = Registry()
        ctx.registry.add("placed-pickup", {"test"}, self.action, fixture="loaded", cell="FortGreenwall01")
        self.args.names = ["placed-pickup"]
        self.args.ref, self.args.quantity, self.args.taker = 1, 1, "guest"
        ctx.command_scenario(self.args)
        ctx.command_scenario(self.args)
        self.assertEqual(self.action.call_count, 2)
        (ctx.host.control / "boot.json").write_text(json.dumps(self.boot | dict(scenario="observe")))
        with self.assertRaisesRegex(Inconclusive, "fresh duo after observe"):
            ctx.command_scenario(self.args)
        self.assertEqual(self.action.call_count, 2)

    def test_final_status_waits_for_a_busy_game_without_repeating_the_action(self):
        ctx = self.ctx
        ctx.guest.rpc.side_effect = [None, self.sample()]
        ctx.command_scenario(self.args)
        self.action.assert_called_once()
        self.assertEqual(self.read()["verdict"], "PASS")
        self.assertEqual(ctx.guest.rpc.call_count, 2)

    def test_a_dead_game_is_not_a_missing_sample(self):
        self.ctx.guest.rpc.return_value = None
        self.ctx.game_exited.return_value = True
        with self.assertRaisesRegex(TestFailure, "exited"):
            self.ctx.command_scenario(self.args)
        self.assertEqual(self.read()["verdict"], "FAIL")

    def test_a_silent_game_with_a_heartbeat_file_cannot_pass(self):
        self.ctx.guest.rpc.return_value = None
        (self.ctx.guest.control / "status.json").write_text(json.dumps(self.sample(heartbeat_ms=1234)))
        with patch("coop_harness.attempt.STATUS_WAIT", 0), self.assertRaisesRegex(TestFailure, "did not answer"):
            self.ctx.command_scenario(self.args)
        self.assertEqual(self.read()["verdict"], "FAIL")

    def test_changed_install_is_not_attributed_to_the_previous_deployment(self):
        self.dll.write_bytes(b"reloaded")
        with self.assertRaisesRegex(Inconclusive, "DLL"):
            self.ctx.command_scenario(self.args)
        self.assertFalse(self.history()["commit"])
        self.action.assert_not_called()

    def test_process_mismatch_blocks_a_stale_launch_record(self):
        self.ctx.game_process.return_value = 24
        with self.assertRaisesRegex(Inconclusive, "process"):
            self.ctx.command_scenario(self.args)
        self.action.assert_not_called()

    def test_inn_setup_checks_both_cells_before_moving_either_player(self):
        self.ctx.console_on = Mock()
        with patch.object(carry, "read", side_effect=[dict(cell=carry.INN), dict(cell=42)]):
            with self.assertRaisesRegex(Inconclusive, "RiverwoodSleepingGiantInn"):
                carry.place_at_tankard(self.ctx)
        self.ctx.console_on.assert_not_called()

    def test_missing_movie_at_shutdown_cannot_leave_a_pass_in_history(self):
        self.args.review = True
        recorder = Mock(returncode=1)
        recorder.poll.return_value = None
        recorder.communicate.return_value = (None, "no frames")
        with patch("coop_harness.video.start_video", return_value=recorder):
            with self.assertRaisesRegex(Inconclusive, "video"):
                self.ctx.command_scenario(self.args)
        self.action.assert_called_once_with(self.ctx)
        self.assertEqual(self.history()["verdict"], "INCONCLUSIVE")
        self.assertEqual(self.read()["verdict"], "INCONCLUSIVE")

    def test_interrupt_propagates_without_leaving_a_capture_or_observer(self):
        self.action.side_effect = KeyboardInterrupt
        previous = self.ctx.observe
        with self.assertRaises(KeyboardInterrupt):
            self.ctx.command_scenario(self.args)
        self.assertIs(self.ctx.observe, previous)
        self.assertFalse(self.ctx.STATUS_AT_FAILURE)
        self.assertFalse(hasattr(self.ctx, "run_dir"))
        self.assertIsNone(self.ctx.phase)
