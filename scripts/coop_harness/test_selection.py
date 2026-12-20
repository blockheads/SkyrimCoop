"""Planning a batch must not start Skyrim or turn a filtered run into a pass."""
import argparse
import io
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from types import ModuleType
from unittest.mock import Mock, patch

from .errors import TestFailure
from .session import Session


class ScenarioSelection(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        self.ctx.run_selected = Mock(side_effect=AssertionError("dry runs must not drive the games"))
        self.output = io.StringIO()

    def scenario(self, names=(), tag=None):
        args = argparse.Namespace(hold=0, names=names, tag=tag, repeat=1, dry_run=True)
        with redirect_stdout(self.output):
            self.ctx.command_scenario(args)
        return self.output.getvalue()

    def test_empty_tag_result_names_every_separate_mount_scenario_before_refusing(self):
        with self.assertRaisesRegex(TestFailure, "No scenarios selected"):
            self.scenario(tag="mounts")
        output = self.output.getvalue()
        self.assertIn("duo --load-only --keep-running --cell Riverwood", output)
        for name in ("native-mounts", "native-mounted-join", "guest-horse-in-trap",
                     "native-mounts-bank", "riders-hit-through-each-other"):
            self.assertIn("scenario " + name, output)
        self.assertNotIn("Would run scenario", output)

    def test_each_nonstandard_start_has_a_launch_and_pickup_has_a_real_reference(self):
        for flow in self.ctx.registry.values():
            with self.subTest(flow=flow.name):
                self.assertEqual(bool(flow.cell), flow.fixture == "loaded")
                self.assertEqual(bool(flow.save), "late-save" in flow.tags)
                self.assertIn("--keep-running", flow.launch())
        output = self.scenario(["placed-pickup"])
        self.assertIn("--cell FortGreenwall01", output)
        self.assertIn("scenario placed-pickup --object 000F83CC --taker guest", output)

    def test_story_save_and_ordinary_scene_have_different_starts(self):
        output = self.scenario(["elder-scroll-vision-reaches-party", "guest-horse-in-trap"])
        self.assertIn("--save LateAfterElderKnowledge", output)
        self.assertIn("duo --keep-running\n    scripts/coop_test.py scenario guest-horse-in-trap", output)

    def test_recorded_scenes_can_require_a_save_too(self):
        flow = self.ctx.registry["faendal-letter"]
        self.assertEqual(flow.fixture, "scene")
        self.assertIn("--save LateAfterDragonslayerBackinSkyrim", flow.launch())

    def test_record_export_declares_the_start_it_will_replay(self):
        from .actions.repro import export_scenario

        for verb in ("needs_save", "scene"):
            entries = [dict(tool=verb, args={"save": "Discarded"}, ok=False),
                       dict(tool=verb, args={"save": "LateX"}, ok=True)]
            name = f"draft_{verb}"
            draft = ModuleType(f"coop_harness.scenarios.recorded.{name}")
            exec(export_scenario(entries, name, "From a save", []), vars(draft))
            self.ctx.registry.discover(draft)
            self.assertNotIn(name, self.ctx.registry)
            plan = self.ctx.scenario_plan([name], None)
            self.assertEqual(plan.selected, [name])
            flow = self.ctx.registry.launches[name]
            self.assertEqual(flow.save, "LateX")
            self.assertEqual(flow.fixture, "scene" if verb == "scene" else "saved-story")
            replay = Mock()
            flow.run(replay)
            if verb == "scene":
                replay.scene.assert_called_once_with(save="LateX", at=None, pin=True)
            else:
                replay.needs_save.assert_called_once_with("LateX")

    def test_a_second_export_cannot_replace_an_undiscovered_draft(self):
        with tempfile.TemporaryDirectory() as folder, patch("coop_harness.actions.repro.ROOT", Path(folder)):
            drafts = Path(folder) / "scripts/coop_harness/scenarios/recorded"
            drafts.mkdir(parents=True)
            self.ctx.REPRO_RECORDING = Path(folder) / "record.jsonl"
            self.ctx.REPRO_RECORDING.write_text('{"tool":"needs_save","args":{"save":"LateX"},"ok":true}\n')
            self.ctx.record_export("first-run", "Original")
            draft = drafts / "first_run.py"
            original = draft.read_text()
            for name in ("first-run", "first_run", "native-chest", "../bad", "__init__"):
                with self.subTest(name=name), self.assertRaises(TestFailure):
                    self.ctx.record_export(name, "Replacement")
            self.assertEqual(draft.read_text(), original)

    def test_explicit_names_keep_order_and_do_not_override_an_unrelated_tag(self):
        plan = self.ctx.scenario_plan(["native-mounts", "native-mounts", "native-barter",
                                      "guest-horse-in-trap"], "mounts")
        self.assertEqual(plan.selected, ["native-mounts", "guest-horse-in-trap"])
        self.assertEqual(plan.excluded, {"outside the requested tags": ["native-barter"]})
        self.assertFalse(plan.separate)

    def test_affected_surfaces_the_same_missing_coverage_without_launching_it(self):
        args = argparse.Namespace(check=False, files=["Code/sync/mounts/Seating.cpp"], run=False)
        with redirect_stdout(self.output):
            self.ctx.command_affected(args)
        output = self.output.getvalue()
        self.assertEqual(output.count("scenario native-mounts\n"), 1)
        self.assertIn("scenario native-mounts-bank", output)
        self.assertNotIn("scenario native-supplies", output)

    def test_no_targeted_run_can_pass_by_doing_nothing(self):
        args = argparse.Namespace(check=False, files=["docs/notes.md"], run=True, dry_run=True)
        with redirect_stdout(self.output), self.assertRaisesRegex(TestFailure, "No .*scenarios"):
            self.ctx.command_affected(args)

    def test_no_second_account_explains_the_exclusion(self):
        with patch("coop_harness.runner.CLIENT_USER", ""):
            output = self.scenario(tag="steam,join")
        self.assertIn("guest-joins-by-invite", output)
        self.assertIn("COOP_CLIENT_USER", output)

    def test_named_load_shows_the_fixture_and_does_not_enable_neighbours(self):
        output = self.scenario(["native-barter"])
        self.assertIn("duo --load-only --keep-running --cell WhiterunBelethorsGeneralGoods", output)
        self.assertIn("  native-barter\n", output)
        self.assertNotIn("native-gift", output)
