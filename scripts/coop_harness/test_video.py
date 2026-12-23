"""Exercise the review path without starting a display or opening a game."""
import argparse
from contextlib import ExitStack
import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

from .offline import Failed as Failure
from .errors import TestFailure, Inconclusive
from .session import Session
from .test_lock_orders import status
from .video import review


class Review(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)
        self.ctx.new_run_dir = Mock(return_value=self.folder)
        for game in self.ctx.games:
            game.control = self.folder / (game.name or "host")
            game.read_status = Mock(return_value=status())
        self.ctx.record_flow_history = Mock()
        self.ctx.collect_logs = Mock()
        self.ctx.trail_marks = Mock()
        self.ctx.observe = self.observer = Mock()
        self.captures = []
        recording = patch("coop_harness.video.start_video", side_effect=self.start)
        self.start_video = recording.start()
        self.addCleanup(recording.stop)

    def start(self, ctx, game, path, *, max_bytes):
        self.assertEqual(max_bytes, 1 << 30)
        path.write_bytes(b"movie")
        process = Mock(returncode=0)
        process.poll.return_value = None
        process.communicate.return_value = (None, "start: 1777000000.25,")
        self.captures.append(process)
        return process

    def report(self):
        return json.loads((self.folder / "review.json").read_text())

    def test_timestamp_mouse_and_menu_requests_before_dispatch_and_log_afterwards(self):
        ctx = self.ctx
        ctx.review_dir = self.folder
        with (patch.object(ctx, "game_window", return_value=({}, "9")),
              patch("coop_harness.actions.input.time") as clock,
              patch("coop_harness.actions.input.subprocess.run") as send):
            clock.time_ns.return_value = 1_000_000

            def dispatch(argv, **options):
                ctx.observe.assert_not_called()
                clock.time_ns.return_value += 1000

            send.side_effect = dispatch
            ctx.mouse_on("host", "mousedown")
            ctx.observe.assert_called_once_with("mouse", requested_us=1002, screen="host", action="mousedown", button=1)

        ctx.observe.reset_mock()
        with (patch.object(ctx, "key") as key, patch.object(ctx, "held_a_frame"),
              patch("coop_harness.actions.interface.time") as clock):
            clock.time_ns.return_value = 2_000_000
            key.side_effect = lambda *args: ctx.observe.assert_not_called()
            ctx.tap_key("guest", 0x12)
            ctx.observe.assert_called_once_with("key", requested_us=2000, screen="guest", action="tap", button=18)

    def test_loaded_run_records_both_displays_and_external_controls(self):
        def press(ctx):
            self.assertEqual(ctx.review_dir, self.folder)
            ctx.observe("checkpoint", description="boarding")
            self.request = ctx.hold_key("guest", "e", 0)
            ctx.mouse_on("host", "mousedown")
            ctx.mouse_on("host", "mouseup")

        self.ctx.registry.add("check-video", {"test"}, press, fixture="loaded")
        args = argparse.Namespace(hold=0, names=["check-video"], tag=None, review=True, repeat=1)
        with (patch.object(self.ctx, "check_copy_waits"), patch.object(self.ctx, "game_window", return_value=({}, "9")),
              patch("coop_harness.actions.input.subprocess.run")):
            self.ctx.command_scenario(args)
        report = self.report()
        self.assertEqual(report["videos"], {"host": 1777000000.25, "guest": 1777000000.25})
        events = [e for e in report["events"] if e["event"] in ("checkpoint", "key", "mouse")]
        self.assertEqual([e["event"] for e in events], ["checkpoint", "key", "mouse", "mouse"])
        self.assertEqual(events[1]["screen"], "guest")
        self.assertEqual(report["controls"]["keyboard"], 1)
        self.assertEqual(report["controls"]["mouse"], 2)
        self.assertEqual(report["controls"]["input"], 0)
        self.assertEqual(events[1]["t"], self.request)
        self.observer.assert_any_call("checkpoint", description="boarding")
        self.assertEqual(self.observer.call_args.args, ("result",))
        self.assertFalse(any(c.args[0] in ("key", "mouse") for c in self.observer.call_args_list))
        self.assertIs(self.ctx.observe, self.observer)
        self.assertFalse(hasattr(self.ctx, "review_dir"))
        for process in self.captures:
            process.communicate.assert_called_once_with("q", timeout=15)

    def test_second_display_launch_failure_stops_first(self):
        def fail(ctx, game, path, *, max_bytes):
            if self.captures:
                raise OSError("second capture failed")
            return self.start(ctx, game, path, max_bytes=max_bytes)

        self.start_video.side_effect = fail
        with self.assertRaisesRegex(OSError, "second capture failed"), review(self.ctx, ["ride"]):
            self.fail("setup failed")
        self.captures[0].communicate.assert_called_once()
        self.assertIn("second capture failed", self.report()["failure"])

    def test_preserve_game_failure_and_release_both_captures_on_timeout(self):
        with self.assertRaisesRegex(Failure, "lost seat"), review(self.ctx, ["ride"]):
            stuck = self.captures[1]
            stuck.communicate.side_effect = [subprocess.TimeoutExpired("ffmpeg", 15), (None, "")]
            raise Failure("lost seat")
        self.captures[0].communicate.assert_called_once()
        stuck.kill.assert_called_once()
        self.assertIn("guest video", self.report()["gaps"][0])

    def test_requested_recording_needs_both_movies(self):
        with self.assertRaisesRegex(Inconclusive, "recording: host video"), review(self.ctx, ["ride"]):
            (self.folder / "host.mp4").unlink()
        with self.assertRaisesRegex(Inconclusive, "guest video"), review(self.ctx, ["ride"]):
            self.captures[-1].poll.return_value = 0

    def test_empty_selection_and_dry_run_never_start_capture(self):
        args = argparse.Namespace(hold=0, names=["native-mounts"], tag=None, dry_run=True, review=True, repeat=1)
        self.ctx.command_scenario(args)
        args.tag = "inventory"
        with self.assertRaisesRegex(TestFailure, "No scenarios selected"):
            self.ctx.command_scenario(args)
        self.start_video.assert_not_called()


class GameDisplay(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        self.ctx.allow_instance_user = Mock()
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch("coop_harness.runtime.Path.exists", return_value=True))
        stack.enter_context(patch("coop_harness.runtime.Path.mkdir"))
        self.which = stack.enter_context(patch("coop_harness.runtime.shutil.which", return_value="/usr/bin/xdpyinfo"))
        self.probe = stack.enter_context(patch("coop_harness.runtime.subprocess.run"))
        self.launch = stack.enter_context(patch("coop_harness.runtime.subprocess.Popen"))

    def test_stale_socket_does_not_count_as_a_running_display(self):
        # The X99 socket survived a stopped dummy server. Steam never got a working display.
        self.probe.side_effect = [Mock(returncode=1), Mock(returncode=0)]
        self.ctx.ensure_virtual_display(_game=self.ctx.host)
        self.launch.assert_called_once()
        self.assertIn(self.ctx.host.display, self.launch.call_args.args[0])
        self.ctx.allow_instance_user.assert_called_once_with(_game=self.ctx.host)

    def test_a_live_display_is_reused(self):
        self.probe.return_value.returncode = 0
        self.ctx.ensure_virtual_display(_game=self.ctx.guest)
        self.launch.assert_not_called()
        self.ctx.allow_instance_user.assert_called_once_with(_game=self.ctx.guest)

    def test_missing_probe_is_reported_before_launch(self):
        self.which.return_value = None
        with self.assertRaisesRegex(TestFailure, "xdpyinfo"):
            self.ctx.ensure_virtual_display(_game=self.ctx.host)
        self.launch.assert_not_called()
        self.ctx.allow_instance_user.assert_not_called()

    def test_a_server_that_exits_fails_immediately(self):
        self.probe.return_value.returncode = 1
        self.launch.return_value.poll.return_value = 1
        with (patch("coop_harness.runtime.time.sleep") as wait,
              self.assertRaisesRegex(TestFailure, "Off-screen X server")):
            self.ctx.ensure_virtual_display(_game=self.ctx.host)
        wait.assert_not_called()
        self.ctx.allow_instance_user.assert_not_called()

    def test_a_hung_display_cannot_delay_startup_indefinitely(self):
        self.probe.side_effect = subprocess.TimeoutExpired("xdpyinfo", 2)
        self.launch.return_value.poll.return_value = None
        with (patch("coop_harness.runtime.time.monotonic", side_effect=[10, 21]),
              self.assertRaisesRegex(TestFailure, "Off-screen X server")):
            self.ctx.ensure_virtual_display(_game=self.ctx.guest)
        self.ctx.allow_instance_user.assert_not_called()
