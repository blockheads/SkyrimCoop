"""Run a whole offline batch against the current shape of two native player readings."""
import copy
import io
import json
import os
from contextlib import ExitStack, redirect_stdout
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

from .common import KILL_MOVES_VICTIMS
from .errors import Inconclusive, TestFailure
from .evidence import sample
from .fixtures import Fixtures
from .offline import own_history
from .registry import Registry
from .reporting import deployed_hashes
from .session import Session
from .test_late_reveals import reveal
from .test_lock_orders import LIVE, status


def player(row, role):
    return {"role": role, "player": True, "identity": {"name": "Prisoner"},
            "placement": {"position": [0, 0, 0], "rotation": [0, 0, 0]},
            "mod": {"session_id": (1 << 32) + row, "life": 1}}


def screen(local, other):
    actors = {"20": player(local, "own"), "4278192186": player(other, "copy")}
    return dict(status(), world=actors, ok=True, unverified_callers=0, copy_waits={"late": []})


class Batch(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(redirect_stdout(io.StringIO()))
        root = self.root = Path(stack.enter_context(TemporaryDirectory()))
        stack.enter_context(patch("coop_harness.runtime.TEST_HOME", root))
        stack.enter_context(patch("coop_harness.runtime.time.strftime", return_value="same-second"))
        stack.enter_context(patch("coop_harness.observations.time.sleep"))
        ctx = self.ctx = Session()
        self.addCleanup(ctx.close)
        ctx.registry = Registry()
        self.action = Mock()
        ctx.registry.add("round", [], self.action, doc="Walk together")
        self.args = SimpleNamespace(names=["round"], tag=None, hold=0, repeat=1, shuffle=False,
                                    fail_fast=False, seed=None, no_graph_watch=True)
        for game, row in zip(ctx.games, (screen(1, 2), screen(2, 1))):
            game.control = root / (game.name or "host")
            game.control.mkdir()
            game.install = root
            game.read_status = Mock(side_effect=lambda *, live=False, row=row: copy.deepcopy(row))
        self.host = screen(1, 2)
        ctx.host.read_status.side_effect = lambda **kwargs: copy.deepcopy(self.host)
        self.dll = root / "Data/SKSE/Plugins/SkyrimCoop.dll"
        self.dll.parent.mkdir(parents=True)
        self.dll.write_bytes(b"test")
        self.boot = dict(dll_sha256=deployed_hashes(root), revision="launch-commit", processes={"": 12, "client": 24})
        self.path = ctx.host.control / "boot.json"
        self.path.write_text(json.dumps(self.boot))
        ctx.game_process = Mock(side_effect={"": 12, "client": 24}.__getitem__)
        ctx.load_home = Mock(return_value={"cell_name": "QASmoke"})
        own_history(self)
        ctx.git_head = Mock(return_value="different-checkout")
        for name, value in dict(upgrade_home=None, collect_logs=None, known_lock_patterns=set(),
                                load_order_file=None, head_track_one_sided_line="", settle_baseline=[], save_baseline=None,
                                check_world={}, sample_worlds=[{}, {}], world_sync_problems=[], check_dialogue_trace=[], replay_refusals_line="",
                                replay_refusals_mark={}, trail_marks={"host": 1}, failure_digest="what happened",
                                crash_logs=[], forget_scene=None).items():
            setattr(ctx, name, Mock(return_value=value))

    def run_case(self, **options):
        self.ctx.command_scenario(SimpleNamespace(**(vars(self.args) | options)))

    def history(self):
        return [json.loads(line) for line in self.ctx.history_path().read_text().splitlines()]

    def files(self):
        entry, = self.history()
        folder = Path(entry["evidence"])
        self.assertEqual(json.loads((folder / "result.json").read_text()), entry)
        steps = [json.loads(line) for line in (folder / "steps.jsonl").read_text().splitlines()]
        return entry, folder, steps

    def test_no_change_runs_all_comparisons_and_reports_both_actual_players(self):
        self.run_case()
        self.action.assert_called_once_with(self.ctx)
        entry, folder, steps = self.files()
        self.assertEqual(entry["verdict"], "PASS")
        self.assertEqual(entry["commit"], "launch-commit")
        self.assertEqual(json.loads((folder / "boot.json").read_text()), self.boot)
        self.assertEqual(json.loads((folder / "final.json").read_text())[""], self.host)
        reading, = [e for e in steps if e.get("description") == "owners and copies"]
        self.assertEqual(reading["row"]["client"]["4278192186"], ["copy", 4294967297, 1])
        self.assertEqual(reading["differences"], [])
        self.assertTrue(entry["restored"])
        self.assertEqual(self.ctx.collect_logs.call_count, 2)
        self.assertFalse(hasattr(self.ctx, "run_dir"))

    def test_real_mismatch_fails_in_comparison_even_when_cleanup_restores_the_copy(self):
        self.host["world"]["4278192186"]["mod"]["life"] = 2
        self.ctx.settle_baseline.side_effect = [[], ["wrong cell"]]
        with self.assertRaises(SystemExit):
            self.run_case()
        entry, folder, steps = self.files()
        self.assertEqual(entry["verdict"], "FAIL")
        self.assertFalse(entry["restored"])
        self.assertEqual([f["phase"] for f in entry["findings"]], ["comparison", "cleanup"])
        failure = json.loads((folder / "at-failure.json").read_text())
        self.assertIn("copy life 2", failure["error"])
        self.assertEqual(failure["phase"], "comparison")
        self.assertEqual((folder / "trail.txt").read_text(), "what happened")
        reading, = [e for e in steps if e.get("description") == "owners and copies"]
        self.assertEqual(reading["row"]["host"], self.host["world"])
        self.assertGreater(reading["polls"], 1)
        self.assertIn("copy life 2", reading["differences"][0])

    def test_empty_world_inconclusive_but_live_overlap_still_fails(self):
        self.host["world"] = {}
        self.action.side_effect = lambda ctx: self.host.update(status(LIVE))
        with self.assertRaises(SystemExit):
            self.run_case()
        entry, _, _ = self.files()
        self.assertEqual(entry["verdict"], "FAIL")
        self.assertIn("no local player", entry["result"])
        self.assertIn("overlapped live", entry["result"])

    def test_fast_repeats_get_independent_evidence_and_action_only_controls(self):
        def act(ctx):
            ctx.host.controls.external("keyboard")
            menus = {"GiftMenu"}
            sample(ctx, "open menus", menus)
            menus.clear()

        self.action.side_effect = act
        self.ctx.settle_baseline.side_effect = lambda **kwargs: self.ctx.guest.controls.external("mouse") or []
        self.run_case(repeat=2, shuffle=True, seed=45)
        first, second = self.history()
        self.assertNotEqual(first["evidence"], second["evidence"])
        for entry in (first, second):
            self.assertEqual(entry["seed"], 45)
            self.assertTrue(entry["shuffled"])
            self.assertEqual(entry["action_controls"]["keyboard"], 1)
            self.assertNotIn("mouse", entry["action_controls"])
            self.assertEqual(entry["controls"]["mouse"], 1)
            steps = (Path(entry["evidence"]) / "steps.jsonl").read_text().splitlines()
            self.assertIn(["GiftMenu"], [json.loads(line).get("row") for line in steps])

    def test_bad_sample_cannot_pass_or_replace_an_action_failure(self):
        def act(ctx):
            sample(ctx, "bad payload", object())
            raise ctx.failure("owner switched")

        self.action.side_effect = act
        with self.assertRaises(SystemExit):
            self.run_case()
        entry, _, _ = self.files()
        self.assertEqual(entry["verdict"], "FAIL")
        self.assertIn("owner switched", entry["result"])
        self.assertIn("could not record bad payload", entry["result"])

    def test_wrong_launch_cannot_trigger_a_reset_or_overwrite_a_save(self):
        self.path.write_text(json.dumps(self.boot | dict(load_only=True)))
        with self.assertRaisesRegex(Inconclusive, "connected baseline"):
            self.run_case()
        entry, _, _ = self.files()
        self.assertEqual(entry["verdict"], "INCONCLUSIVE")
        self.ctx.settle_baseline.assert_not_called()
        self.ctx.save_baseline.assert_not_called()
        self.action.assert_not_called()

    def test_saved_story_requires_its_actual_save(self):
        self.ctx.registry.add("scroll", {"late-save"}, self.action, save="LateScroll")
        self.path.write_text(json.dumps(self.boot | dict(save="LateOther")))
        with self.assertRaisesRegex(Inconclusive, "LateScroll"):
            self.run_case(names=["scroll"])
        self.assertFalse(self.history()[0]["passed"])
        self.ctx.save_baseline.assert_not_called()

    def test_changed_deployment_has_no_launch_credit(self):
        self.dll.write_bytes(b"new")
        with self.assertRaisesRegex(Inconclusive, "DLL"):
            self.run_case()
        entry, _, _ = self.files()
        self.assertFalse(entry["commit"])
        self.assertFalse(entry["passed"])
        self.action.assert_not_called()

    def test_only_explicit_relaunch_updates_the_process_record(self):
        self.ctx.game_process = Mock(side_effect={"": 12, "client": 25}.__getitem__)
        self.ctx.record_restart(self.ctx.guest, self.root / "guest-at-menu")
        self.run_case()
        entry, folder, _ = self.files()
        self.assertTrue(entry["passed"])
        boot = json.loads((folder / "boot.json").read_text())
        self.assertEqual(boot["processes"], {"": 12, "client": 25})
        self.assertEqual(boot["restarts"][0]["previous"], 24)
        self.dll.write_bytes(b"changed")
        with self.assertRaises(Inconclusive):
            self.ctx.record_restart(self.ctx.guest, self.root)

    def test_scene_can_pass_without_getting_home_but_cannot_qualify(self):
        self.ctx.registry.add("village", {"scene"}, self.action)
        self.ctx.settle_baseline.side_effect = [[], ["at the inn"]]
        self.run_case(names=["village"])
        entry, _, _ = self.files()
        self.assertEqual(entry["verdict"], "PASS")
        self.assertFalse(entry["restored"])
        self.assertIn("at the inn", entry["notes"][0])

    def test_baseline_retries_missing_read_only_and_preserves_the_verdict(self):
        self.ctx.reset_baseline = Mock()
        self.ctx.check_baseline = Mock(side_effect=[Inconclusive("no reading"), []])
        self.assertEqual(Fixtures.settle_baseline(self.ctx), [])
        self.ctx.reset_baseline.assert_called_once()
        self.ctx.check_baseline.side_effect = Inconclusive("busy")
        with self.assertRaisesRegex(Inconclusive, "busy"):
            Fixtures.settle_baseline(self.ctx, timeout=0)
        self.ctx.check_baseline.side_effect = TestFailure("crashed")
        self.assertEqual(Fixtures.settle_baseline(self.ctx), ["reset failed: crashed"])

    def test_an_order_already_reported_in_this_batch_does_not_poison_its_neighbour(self):
        self.action.side_effect = lambda ctx: self.host.update(status(LIVE))
        with self.assertRaises(SystemExit):
            self.run_case(repeat=2)
        first, second = self.history()
        self.assertIn("overlapped live", first["result"])
        self.assertEqual(second["verdict"], "PASS")
        self.assertEqual(self.action.call_count, 2)

    def test_a_late_copy_fails_only_the_scenario_it_was_late_in(self):
        late = lambda ms: [reveal(ms, copy, "state") for copy in range(7, 18)]
        # Late in the first; quiet; late again, beside a new unverified caller; the games started anew and one late.
        rounds = iter([(late(1), 1), (late(1), 1), (late(1) + late(2), 2), (late(3), 1)])

        def play(ctx):
            rows, callers = next(rounds)
            self.host.update(copy_waits={"late": rows}, unverified_callers=callers)
        self.action.side_effect = play
        with patch("coop_harness.runner.clip_waits", return_value=[]), self.assertRaises(SystemExit):
            self.run_case(repeat=4)
        first, quiet, again, anew = self.history()
        self.assertEqual(quiet["verdict"], "PASS")
        for entry in (first, again, anew):
            self.assertRegex(entry["result"], "unverified_callers=1 .*host revealed 11 late")

    def test_setup_cannot_fail_an_action_that_never_started(self):
        self.ctx.check_dialogue_trace.side_effect = TestFailure("could not clear the dialogue trace")
        with self.assertRaises(SystemExit):
            self.run_case()
        self.action.assert_not_called()
        self.assertEqual(self.history()[0]["verdict"], "INCONCLUSIVE")

    def test_mixed_save_selection_is_refused_before_making_history(self):
        self.ctx.registry.add("scroll", {"late-save"}, self.action, save="LateScroll")
        with self.assertRaisesRegex(Inconclusive, "different saves"):
            self.run_case(names=["round", "scroll"])
        self.action.assert_not_called()
        self.ctx.settle_baseline.assert_not_called()
        self.assertFalse(self.ctx.history_path().exists())

    def test_interrupt_records_the_action_restores_once_then_propagates(self):
        self.action.side_effect = KeyboardInterrupt
        with self.assertRaises(KeyboardInterrupt):
            self.run_case(repeat=2)
        entry, _, steps = self.files()
        self.assertEqual(len(self.history()), 1)
        self.assertEqual(entry["verdict"], "INCONCLUSIVE")
        self.assertTrue(entry["restored"])
        self.assertEqual(self.ctx.settle_baseline.call_count, 2)
        self.assertTrue(any(row.get("error") == "interrupted" for row in steps))
        self.assertFalse(hasattr(self.ctx, "run_dir"))

    def test_commit_and_clean_checkout_must_match_for_a_shuffled_pass_to_count(self):
        from .runner import summarize_history

        self.path.write_text(json.dumps(self.boot | dict(dirty=False)))
        self.ctx.checkout_dirty = Mock(return_value=False)
        self.run_case(shuffle=True)
        first, = self.history()
        self.assertEqual(first["harness_commit"], "different-checkout")
        self.assertFalse(first["gate_eligible"])
        self.ctx.git_head.return_value = self.boot["revision"]
        self.ctx._loaded_harness = None  # a new process
        self.run_case(shuffle=True)
        self.assertEqual(summarize_history(self.history())["round"]["shuffled_streak"], 1)
        with patch.dict(os.environ, {KILL_MOVES_VICTIMS: "wolf"}):  # a partial run
            self.run_case(shuffle=True)
        self.assertFalse(self.history()[-1]["gate_eligible"])
        self.ctx.checkout_dirty.return_value = True
        self.ctx._loaded_harness = None
        self.run_case(shuffle=True)
        self.assertEqual(summarize_history(self.history())["round"]["shuffled_streak"], 1)

    def test_a_run_reports_the_harness_its_process_loaded_and_a_checkout_changed_since_is_not_eligible(self):
        # The process loaded a clean checkout; a commit made since must not tag its later runs.
        self.path.write_text(json.dumps(self.boot | dict(dirty=False)))
        self.ctx.checkout_dirty = Mock(return_value=False)
        loaded = self.boot["revision"]
        for later_head, later_dirty, eligible in ((loaded, False, True),             # a clean boot, nothing since
                                                  ("committed-after-load", False, False),
                                                  (loaded, True, False)):            # an edit after load
            self.ctx._loaded_harness = None
            self.ctx.git_head.return_value, self.ctx.checkout_dirty.return_value = loaded, False
            self.ctx.loaded_harness()
            self.ctx.git_head.return_value, self.ctx.checkout_dirty.return_value = later_head, later_dirty
            self.run_case(shuffle=True)
            row = self.history()[-1]
            self.assertEqual(row["harness_commit"], loaded)
            self.assertEqual((row["harness_dirty"], row["gate_eligible"]), (not eligible, eligible))

    def test_swapping_the_same_dll_preserves_its_identity(self):
        self.ctx.record_reload(deployed_hashes(self.root), {"": 2, "client": 2})
        boot = json.loads(self.path.read_text())
        self.assertEqual(boot["revision"], "launch-commit")
        self.assertEqual(len(boot["reloads"]), 1)

    def test_an_overlap_present_on_boot_blocks_setup_without_failing_an_unplayed_story(self):
        self.host.update(status(LIVE))
        with self.assertRaises(SystemExit):
            self.run_case()
        self.action.assert_not_called()
        entry, _, _ = self.files()
        self.assertEqual(entry["verdict"], "INCONCLUSIVE")
        self.assertIn("overlapped live", entry["result"])

    def test_acknowledged_reload_changes_the_running_build_and_keeps_launch_hashes(self):
        self.dll.write_bytes(b"new client")
        self.ctx.record_reload(deployed_hashes(self.root), {"": 7, "client": 4})
        self.run_case()
        entry, folder, _ = self.files()
        self.assertEqual(entry["commit"], "different-checkout")
        current = json.loads((folder / "boot.json").read_text())
        self.assertEqual(current["dll_sha256"], deployed_hashes(self.root))
        swap, = current["reloads"]
        self.assertEqual(swap["previous"]["dll_sha256"], self.boot["dll_sha256"])
        self.assertEqual(swap["previous"]["revision"], "launch-commit")
        self.assertEqual(swap["generations"]["client"], 4)
        self.dll.write_bytes(b"changed while swapping")
        with self.assertRaises(Inconclusive):
            self.ctx.record_reload(current["dll_sha256"], {})
        self.assertEqual(json.loads(self.path.read_text()), current)
