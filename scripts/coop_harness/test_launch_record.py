"""A single game restarting inside a scenario must not erase the pair's launch options."""
import argparse
import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch
from contextlib import redirect_stderr
from io import StringIO

from . import runtime
from .errors import Inconclusive
from .session import Session


class LaunchRecord(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        ctx = self.ctx = Session()
        self.addCleanup(ctx.close)
        for game in ctx.games:
            game.install = self.root
            game.control = self.root / (game.name or "host")
            game.control.mkdir()
        self.plugins = self.root / "Data/SKSE/Plugins"
        self.plugins.mkdir(parents=True)
        (self.plugins / "SkyrimCoop.dll").write_bytes(b"direct")
        self.record = ctx.host.control / "boot.json"
        self.record.write_text('{"save":"LateX"}')
        self.args = argparse.Namespace(cell="Riverwood", save=None, level=None, npc=None, keep_running=True,
                                       run_dir=self.root, seconds=10)
        ctx.git_head = Mock(return_value="abcd")
        ctx.game_process = Mock(side_effect=lambda name: 2 if name else 1)
        ctx.crash_logs = Mock(return_value=[])
        ctx.prefix_processes = Mock(return_value=[])
        ctx.shown = Mock(return_value=False)
        for operation in ("stop_game", "check_prerequisites", "go_first", "ensure_virtual_display", "deploy_dll", "deploy_crash_logger",
                          "prepare_prefix", "start_game", "await_launch", "collect_logs", "check_for_crash"):
            setattr(ctx, operation, Mock())

    def test_host_relaunch_keeps_the_pairs_original_world(self):
        with patch.object(runtime, "PLUGINS", self.plugins):
            self.ctx.start_launch(self.args, self.root, _game=self.ctx.host)
        self.assertEqual(self.ctx.booted_save(), "LateX")
        self.assertTrue(self.ctx.booted_from_save())

    def test_new_pair_cannot_inherit_old_arguments_if_its_guest_wont_launch(self):
        self.ctx.start_game.side_effect = [Mock(), OSError("guest launch")]
        with patch.object(runtime, "PLUGINS", self.plugins), self.assertRaisesRegex(OSError, "guest launch"):
            self.ctx.command_duo(self.args)
        self.assertFalse(self.record.exists())

    def test_full_launch_records_direct_plugin_and_preserves_restart_options(self):
        ctx = self.ctx
        ctx.start_session = Mock(return_value=dict(port=3456))
        for operation in ("run_console", "face_actor", "save_home", "save_baseline", "check_same_world"):
            setattr(ctx, operation, Mock())
        ctx.wait_for = Mock(side_effect=[[1, 2, 3], {"host": {1: [1, 2, 3]}, "client": {2: [1, 2, 3]}}])
        with patch.object(runtime, "PLUGINS", self.plugins):
            ctx.command_duo(self.args)
        boot = json.loads(self.record.read_text())
        self.assertFalse(boot["load_only"])
        self.assertEqual(boot["dll_sha256"], {"SkyrimCoop.dll": hashlib.sha256(b"direct").hexdigest()})
        self.assertEqual(boot["cell"], "Riverwood")
        ctx.command_duo = Mock()
        ctx.stop_duo = Mock()
        ctx.settle_baseline = Mock(return_value=[])
        ctx.check_world = Mock()
        ctx.restart_duo()
        args = ctx.command_duo.call_args.args[0]
        self.assertEqual(args.cell, "Riverwood")
        self.assertFalse(hasattr(args, "dll_sha256"))

    def test_loaded_save_is_not_a_connected_story_fixture(self):
        self.record.write_text(json.dumps(dict(save="LateX", load_only=True)))
        self.assertIsNone(self.ctx.booted_save())
        self.assertFalse(self.ctx.booted_from_save())
        with self.assertRaisesRegex(Inconclusive, "needs the duo"):
            self.ctx.needs_save("LateX")

    def test_change_between_launches_blocks_attribution_to_one_build(self):
        self.args.load_only = True
        def deploy(folder, *, _game):
            if _game is self.ctx.guest:
                (self.plugins / "SkyrimCoop.dll").write_bytes(b"replacement")
        self.ctx.start_game.side_effect = deploy
        output = StringIO()
        with (patch.object(runtime, "PLUGINS", self.plugins), redirect_stderr(output),
              self.assertRaises(SystemExit) as aborted):
            self.ctx.command_duo(self.args)
        self.assertEqual(aborted.exception.code, 1)
        self.assertIn("INCONCLUSIVE: the deployed DLLs changed", output.getvalue())
        self.assertFalse(self.record.exists())
        self.assertEqual(self.ctx.stop_game.call_count, 2)
        self.assertFalse(any(c.kwargs["_game"] is self.ctx.guest for c in self.ctx.await_launch.call_args_list))
