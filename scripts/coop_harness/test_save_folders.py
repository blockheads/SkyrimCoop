"""Fresh launches protect both prefixes even when Skyrim or the harness stops early."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from coop_harness import suite
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.reporting import FlowResult


class SaveFolders(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.ctx = Mock(launch_deaths=[])  # a Session starts with none
        self.ctx.duo_lock.return_value.role = "holder"
        self.ctx.duo_games_running.return_value = False
        self.ctx.games = []
        self.ctx.host.control = self.root
        self.folders = []
        for side in ("host", "client"):
            prefix = self.root / side
            game = Mock(prefix=prefix, my_games=prefix / "pfx/drive_c/Documents/My Games/Skyrim Special Edition")
            self.ctx.games.append(game)
            folder = game.my_games / "Saves"
            folder.mkdir(parents=True)
            (game.my_games / "SKSE").mkdir()
            self.folders.append(folder)
        self.host, self.guest = self.folders

    def launch(self, name="party-save"):
        flow = Mock(tags=(), fixture="loaded", save="", cell="")
        flow.name = name
        with patch.object(suite, "loaded_result", return_value=FlowResult(name, 0, [], True, {})):
            return suite.play_shared(self.ctx, flow, self.root, None, last=True)[0]

    @staticmethod
    def write(folder, stem, *, receipt=True):
        save = folder / (stem + ".ess")
        temp = folder / (stem + ".ess.tmp")
        temp.write_bytes(b"TESV_SAVEGAME game")
        save.with_suffix(".skse").write_bytes(b"SKSE data")
        temp.rename(save)
        if receipt:
            with (folder.parent / "SKSE/skse64.log").open("a") as log:
                log.write(f"save name is {stem}\ncreating co-save\ncleared save path\n")
        return save

    def test_both_directories_return_after_success_failure_and_interrupt(self):
        for folder in self.folders:
            (folder / "old.ess").write_bytes(b"old")
            (folder / "other").mkdir()
        for name in ("party-save", "native-death"):
            for failure in (None, TestFailure("failed"), KeyboardInterrupt()):
                seen = []

                def launch(args, *, failure=failure, seen=seen):
                    seen.extend([list(f.iterdir()) for f in self.folders])
                    if failure:
                        raise failure

                self.ctx.command_duo.side_effect = launch
                with self.subTest(name=name, failure=failure):
                    if isinstance(failure, KeyboardInterrupt):
                        with self.assertRaises(KeyboardInterrupt):
                            self.launch(name)
                    else:
                        self.assertEqual(bool(self.launch(name).failures), bool(failure))
                    self.assertEqual(seen, [[], []])
                    for folder in self.folders:
                        self.assertEqual((folder / "old.ess").read_bytes(), b"old")
                        self.assertTrue((folder / "other").is_dir())

    def test_saves_set_aside_by_a_killed_harness_return_before_the_next_launch(self):
        previous = self.guest.with_name("Saves.coop-prior")
        self.guest.rename(previous)
        (previous / "old.ess").write_bytes(b"old")
        for left in (None, "empty", "save"):
            if left:
                self.guest.rename(previous)
                (self.guest / "SkyrimCoop").mkdir(parents=True)
            if left == "save":
                (self.guest / "Autosave2_killed.ess").write_bytes(b"game")
            seen = []
            self.ctx.command_duo.side_effect = lambda args, seen=seen: seen.extend(p.name for p in self.guest.iterdir())
            with self.subTest(left=left):
                self.assertFalse(self.launch("party-uses-door").failures)
                self.assertEqual(seen, ["old.ess"])
                self.assertEqual((self.guest / "old.ess").read_bytes(), b"old")
                self.assertFalse(previous.exists())
                kept = list(self.guest.parent.glob("coop-unclaimed-*/Saves/*.ess"))
                self.assertEqual([p.name for p in kept], ["Autosave2_killed.ess"] if left == "save" else [])

    def test_the_games_empty_capture_directory_goes_with_the_staged_folder(self):
        self.ctx.command_duo.side_effect = lambda args: [(f / "SkyrimCoop").mkdir() for f in self.folders]
        self.assertFalse(self.launch().failures)
        for folder in self.folders:
            self.assertEqual(list(folder.iterdir()), [])
            self.assertEqual(sorted(p.name for p in folder.parent.iterdir()), ["SKSE", "Saves"])

    def test_both_folders_are_checked_before_either_moves(self):
        (self.host / "old.ess").touch()
        previous = self.guest.with_name("Saves.coop-prior")
        previous.touch()
        result = self.launch()
        self.ctx.command_duo.assert_not_called()
        self.assertIsInstance(result.failures[0][1], Inconclusive)
        self.assertTrue((self.host / "old.ess").exists())
        self.assertTrue(previous.is_file())

    def test_a_baseline_written_twice_stays(self):
        def launch(args):
            self.write(self.host, "coop-baseline")
            self.write(self.host, "coop-baseline")

        self.ctx.command_duo.side_effect = launch
        self.assertFalse(self.launch("party-uses-door").failures)
        self.assertTrue((self.host / "coop-baseline.ess").exists())

    def test_travel_removes_only_new_pairs_written_here_even_on_failure(self):
        original = self.write(self.host, "Autosave1_old")

        def launch(args):
            self.write(self.host, "Autosave1_old")
            self.write(self.host, "Autosave2_new")
            self.write(self.guest, "Quicksave0_new")
            self.write(self.host, "Autosave3_foreign", receipt=False)
            changed = self.write(self.host, "Autosave4_changed")
            changed.write_bytes(b"TESV_SAVEGAME replacement")
            raise TestFailure("after travel")

        self.ctx.command_duo.side_effect = launch
        self.assertTrue(self.launch("party-uses-door").failures)
        self.assertTrue(original.exists())
        for stem in ("Autosave1_old", "Autosave3_foreign", "Autosave4_changed"):
            for suffix in (".ess", ".skse"):
                self.assertTrue((self.host / (stem + suffix)).exists())
        self.assertFalse(list(self.host.glob("Autosave2_new.*")))
        self.assertFalse(list(self.guest.glob("Quicksave0_new.*")))

    def test_staged_launch_keeps_unverified_leftovers_separate_from_originals(self):
        old = self.host / "Autosave2_same.ess"
        old.write_bytes(b"original")

        def launch(args):
            (self.host / old.name).write_bytes(b"other")
            raise KeyboardInterrupt()

        self.ctx.command_duo.side_effect = launch
        with self.assertRaises(KeyboardInterrupt):
            self.launch()
        self.assertEqual(old.read_bytes(), b"original")
        kept, = self.host.parent.glob("coop-unclaimed-*/Saves/*.ess")
        self.assertEqual(kept.read_bytes(), b"other")

    def test_folders_restored_only_after_both_games_stop(self):
        for folder in self.folders:
            (folder / "old").touch()
        self.ctx.stop_duo.side_effect = lambda: self.assertFalse(any((p / "old").exists() for p in self.folders))
        result = self.launch()
        self.assertFalse(result.failures)
        self.assertTrue(all((p / "old").exists() for p in self.folders))

    def test_ignore_stale_log_entries_and_appended_prelaunch_entries(self):
        self.write(self.host, "Autosave1_stale")
        for path in self.host.iterdir():
            path.unlink()

        def launch_unchanged(args):
            self.write(self.host, "Autosave1_stale", receipt=False)

        self.ctx.command_duo.side_effect = launch_unchanged
        self.launch("journey-dungeon-trip")
        self.assertTrue((self.host / "Autosave1_stale.ess").is_file())

        def launch_appended(args):
            self.write(self.host, "Autosave1_stale", receipt=False)
            self.write(self.host, "Autosave2_fresh", receipt=True)

        self.ctx.command_duo.side_effect = launch_appended
        self.launch("journey-dungeon-trip")
        self.assertTrue((self.host / "Autosave1_stale.ess").is_file())
        self.assertFalse(list(self.host.glob("Autosave2_fresh.*")))

    def test_failed_stop_leaves_live_files_and_prior_saves_untouched(self):
        (self.host / "old.ess").write_bytes(b"old")

        def launch(args):
            self.write(self.host, "Autosave2_live")
            self.ctx.duo_games_running.return_value = True

        self.ctx.command_duo.side_effect = launch
        result = self.launch("party-uses-door")
        self.assertTrue(result.failures)
        self.assertTrue((self.host / "Autosave2_live.ess").is_file())

    def test_no_launch_if_a_prefix_points_to_another_folder(self):
        self.host.rmdir()
        self.host.symlink_to(self.guest)
        result = self.launch()
        self.ctx.command_duo.assert_not_called()
        self.assertIsInstance(result.failures[0][1], Inconclusive)
