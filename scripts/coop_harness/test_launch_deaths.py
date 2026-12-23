"""A launch that provably died in Wine's start-up, before our DLL, is relaunched once and recorded, never hidden."""
import argparse
import io
import json
import os
import tempfile
import time
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from . import suite
from .errors import GameCrash, LaunchDeath
from .offline import own_history
from .reporting import FlowResult
from .session import Session

LOADER_LOG = """skse64 loader 02030010 01DD8EA46A192931 6.2 (9200)
launching: SkyrimSE.exe (Z:\\game\\SkyrimSE.exe)
Launching Z:\\game\\SkyrimSE.exe failed (731).
"""


class LaunchDeaths(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        ctx = self.ctx = Session()
        self.addCleanup(ctx.close)
        self.game = ctx.host
        self.game.install = self.root / "game"
        self.game.my_games = self.root / "My Games"
        self.game.control = self.root / "control"
        for path in (self.game.my_games / "SKSE", self.game.install / "Data/SKSE/Plugins/logs", self.game.control):
            path.mkdir(parents=True)
        self.run_dir = self.root / "run"
        self.run_dir.mkdir()
        ctx.crash_logs = Mock(return_value=[])
        ctx.KNOWN_CRASHES = {"": set(), "client": set()}
        ctx.check_for_crash = Mock()
        ctx.observe = Mock()
        ctx.prefix_processes = Mock(return_value=[1])

    def launcher(self, running=True):
        proton = self.run_dir / "proton.log"
        proton.write_text("fsync: up and running.\n")
        return Mock(started_at=time.time() - 1, proton_log=proton, poll=Mock(return_value=None if running else 0))

    def write(self, path, text, age=0.0):
        path.write_text(text)
        if age:
            os.utime(path, (time.time() - age, time.time() - age))

    def test_each_named_signature_proves_a_death_and_nothing_else_does(self):
        ctx, launcher = self.ctx, self.launcher()
        self.assertIsNone(ctx.launch_death(launcher, _game=self.game))
        loader = self.game.my_games / "SKSE/skse64_loader.log"
        self.write(loader, LOADER_LOG, age=60)  # an earlier launch's log proves nothing
        self.assertIsNone(ctx.launch_death(launcher, _game=self.game))
        self.write(loader, LOADER_LOG)
        self.assertEqual(ctx.launch_death(launcher, _game=self.game),
                         "skse64_loader.log: Launching SkyrimSE.exe failed (731)")
        loader.unlink()
        for line, marker in (("0024:err:win:get_desktop_window failed to start explorer 1\n",
                              "get_desktop_window failed to start explorer"),
                             ("00f4:err:winediag:nodrv_CreateWindow Application tried to create a window\n",
                              "nodrv_CreateWindow")):
            launcher = self.launcher()
            launcher.proton_log.write_text(line)
            self.assertEqual(ctx.launch_death(launcher, _game=self.game), f"proton.log: {marker}")
        launcher = self.launcher(running=False)
        self.assertEqual(ctx.launch_death(launcher, _game=self.game), "the launcher exited with no new SKSE or plugin log")
        self.write(self.game.my_games / "SKSE/skse64.log", "SKSE64 runtime: initialize\n")
        self.assertIsNone(ctx.launch_death(launcher, _game=self.game))  # SKSE ran: not before our DLL
        self.assertIsNone(ctx.launch_death(Mock(), _game=self.game))  # a launcher without its start record

    def test_only_the_games_own_wine_server_is_raised(self):
        ctx = self.ctx
        ctx.prefix_processes, ctx.sudo = Mock(return_value=[11, 12, 13]), Mock(return_value=Mock(returncode=0))
        names = {11: "Main", 12: "wineserver", 13: "services.exe"}
        with patch.object(Path, "exists", return_value=True), \
             patch.object(Path, "read_text", autospec=True, side_effect=lambda path: names[int(path.parent.name)] + "\n"):
            ctx.raise_wine_server(_game=self.game)
        ctx.sudo.assert_called_once_with("renice", "-n", "-10", "-p", "12")

    def test_the_heartbeat_wait_stops_at_once_on_the_loaders_failure(self):
        ctx, launcher = self.ctx, self.launcher()
        self.write(self.game.my_games / "SKSE/skse64_loader.log", LOADER_LOG)
        self.game.read_status = Mock(return_value=None)
        args = argparse.Namespace(main_menu=True, vanilla=False, save=None, cell="x", boot_timeout=240, world_timeout=1)
        started = time.monotonic()
        with self.assertRaises(LaunchDeath) as raised:
            ctx.await_launch(args, launcher, _game=self.game)
        self.assertLess(time.monotonic() - started, 5)
        self.assertEqual(raised.exception.signature, "skse64_loader.log: Launching SkyrimSE.exe failed (731)")

    def relaunching(self, *outcomes):
        """await_launch answers with `outcomes` in turn; start_launch registers a new launch as the real one does."""
        ctx = self.ctx
        ctx.await_launch = Mock(side_effect=list(outcomes))
        ctx.stop_game = Mock(return_value=True)
        ctx.collect_logs = Mock()
        self.relaunched = []

        def start_launch(args, run_dir, *, _game=None):
            launcher = f"second {_game.name or 'host'} launcher"
            self.relaunched.append(_game)
            ctx.pending_launches[_game.name] = dict(args=args, launcher=launcher, run_dir=run_dir, relaunched=False)
            return launcher
        ctx.start_launch = Mock(side_effect=start_launch)
        for game in ctx.games:
            ctx.pending_launches[game.name] = dict(args=argparse.Namespace(), launcher=self.launcher(),
                                                   run_dir=self.run_dir, relaunched=False)
        return ctx

    def test_a_death_is_kept_recorded_and_relaunched_once(self):
        crash = self.root / "crash-2026-12-17-20-51-52.log"
        crash.write_text("77397+0x31")
        ctx = self.relaunching(LaunchDeath("", "proton.log: nodrv_CreateWindow"), "alive")
        ctx.crash_logs = Mock(return_value=[crash])
        self.assertEqual(ctx.await_or_relaunch(_game=self.game), "alive")
        ctx.stop_game.assert_called_once_with(_game=self.game)
        self.assertEqual(self.relaunched, [self.game])
        self.assertEqual(ctx.await_launch.call_args.args[1], "second host launcher")
        [record] = ctx.launch_deaths
        self.assertEqual((record["game"], record["signature"]), ("host", "proton.log: nodrv_CreateWindow"))
        kept = Path(record["logs"])
        self.assertTrue((kept / "proton.log").exists() and (kept / crash.name).exists())
        self.assertIn(crash, ctx.KNOWN_CRASHES[""])  # its consequence is kept with it, not reported again
        ctx.observe.assert_called_once_with("launch_death", **record)

    def test_the_scenario_after_a_relaunch_does_not_report_the_deaths_crash_as_new(self):
        # The guest's explorer death was relaunched, and the run still failed "guest crashed".
        from .attempt import Attempt
        crash = self.root / "crash-2026-12-18-06-16-56.log"
        crash.write_text("77397+0x31")
        ctx = self.relaunching(LaunchDeath("client", "proton.log: get_desktop_window failed to start explorer"),
                               "alive")
        launch = dict(started=time.time(), prior_crashes={"": [], "client": []})  # listed before the launch
        ctx.crash_logs = Mock(side_effect=lambda name: [crash] if name == "client" else [])
        ctx.await_or_relaunch(_game=ctx.guest)
        [record] = ctx.launch_deaths
        self.assertEqual(record["crashes"], [crash.name])
        ctx.git_head = Mock(return_value="abc")
        ctx.checkout_dirty = Mock(return_value=False)
        ctx.game_process = Mock(return_value=None)
        ctx.record_boot(argparse.Namespace(), self.run_dir, launch)
        self.assertEqual(json.loads((self.game.control / "boot.json").read_text())["launch_deaths"], [record])
        ctx.registry = Mock(launches={"next": SimpleNamespace(save=None, fixture="saved", cell=None, name="next")})
        ctx.new_run_dir = Mock(return_value=self.root / "next")
        (self.root / "next").mkdir()
        ctx.crash_report = Mock(return_value="report")
        attempt = Attempt(ctx, "next", False)
        with patch("coop_harness.attempt.validate_games"), patch("coop_harness.attempt.validate_fixture"):
            attempt.launch()  # no GameCrash: the death's crash was kept with it
        self.assertIn(crash, attempt.prior_crashes["client"])
        # A crash after the relaunch is still new.
        later = self.root / "crash-2026-12-18-06-20-00.log"
        later.write_text("crash")
        ctx.crash_logs = Mock(side_effect=lambda name: [crash, later] if name == "client" else [])
        with self.assertRaises(GameCrash):
            attempt.crashes()

    def test_the_hosts_own_death_at_the_heartbeat_is_relaunched_as_the_guests_is(self):
        for game in self.ctx.games:
            with self.subTest(game=game.name or "host"):
                ctx = self.relaunching()
                del ctx.await_launch  # the real one names the game that died
                args = argparse.Namespace(main_menu=True, boot_timeout=5, world_timeout=5)
                game.read_status = lambda: dict(pid=1) if self.relaunched else None
                ctx.pending_launches[game.name].update(args=args)
                ctx.pending_launches[game.name]["launcher"].proton_log.write_text("00f4:err:winediag:nodrv_CreateWindow\n")
                with patch("coop_harness.runtime.main_menu_ready", return_value=True):
                    ctx.await_or_relaunch(_game=game)
                self.assertEqual(self.relaunched, [game])

    def test_a_games_crash_logs_and_reports_are_read_from_its_own_my_games(self):
        game = self.ctx.guest
        game.my_games = self.root / "Documents/My Games"
        crash = game.my_games / "SKSE/crash-1.log"
        crash.parent.mkdir(parents=True)
        crash.write_text("")
        self.assertEqual(Session.crash_logs(self.ctx, "client"), [crash])
        self.assertEqual(self.ctx.reports_folder("client"), game.my_games / "SkyrimCoop/reports")

    def test_a_second_death_in_the_same_launch_fails(self):
        ctx = self.relaunching(LaunchDeath("", "a"), LaunchDeath("", "b"))
        with self.assertRaises(LaunchDeath):
            ctx.await_or_relaunch(_game=self.game)
        self.assertEqual(len(self.relaunched), 1)
        self.assertEqual(len(ctx.launch_deaths), 1)

    def test_a_crash_after_our_dll_loaded_is_never_relaunched(self):
        ctx = self.relaunching(GameCrash("host crashed: XAudio2_7"))
        with self.assertRaises(GameCrash):
            ctx.await_or_relaunch(_game=self.game)
        self.assertEqual(self.relaunched, [])
        self.assertEqual(ctx.launch_deaths, [])

    def test_the_host_past_its_heartbeat_keeps_its_launcher_when_the_guest_is_relaunched(self):
        ctx = self.relaunching()
        waited = []

        def await_launch(args, launcher, *, _game=None):
            waited.append(launcher)
            ctx.pending_launches.pop("", None)  # the host's heartbeat
            if len(waited) == 1:
                raise LaunchDeath("client", "proton.log: nodrv_CreateWindow")  # while the host's world loads
        ctx.await_launch = Mock(side_effect=await_launch)
        ctx.await_or_relaunch(_game=self.game)
        self.assertEqual(self.relaunched, [ctx.guest])
        self.assertIs(waited[0], waited[1])

    def test_the_guests_windowless_crash_while_the_duo_waits_on_the_host_relaunches_the_guest(self):
        ctx = self.relaunching()
        guest, crash = ctx.guest, self.root / "crash-guest.log"
        crash.write_text("77397+0x31")
        ctx.pending_launches["client"]["launcher"].proton_log.write_text(
            "0024:err:win:get_desktop_window failed to start explorer 1\n")
        ctx.crash_logs = Mock(side_effect=lambda name: [crash] if name == "client" else [])
        del ctx.check_for_crash  # the real one: it sees the guest's crash while the host is awaited
        ctx._next_crash_check = 0.0
        host_waits = []

        def await_launch(args, launcher, *, _game=None):
            if _game is self.game and not host_waits:
                host_waits.append(launcher)
                ctx.check_for_crash()
            return f"{_game.name or 'host'} alive on {launcher}"
        ctx.await_launch = Mock(side_effect=await_launch)
        self.assertEqual(ctx.await_or_relaunch(_game=self.game),
                         f"host alive on {ctx.pending_launches['']['launcher']}")
        self.assertEqual(self.relaunched, [guest])
        self.assertEqual([(d["game"], d["signature"]) for d in ctx.launch_deaths],
                         [("client", "proton.log: get_desktop_window failed to start explorer")])
        # the duo then waits on the relaunched guest, not on the one it started first
        self.assertEqual(ctx.await_or_relaunch(_game=guest),
                         "client alive on second client launcher")

    def test_a_crash_is_a_launch_death_only_before_the_heartbeat_and_with_the_proton_line(self):
        ctx = self.relaunching()
        crash = self.root / "crash-host.log"
        crash.write_text("crash")
        ctx.crash_logs = Mock(side_effect=lambda name: [crash] if name == "" else [])
        del ctx.check_for_crash
        for explained, pending, expected in ((False, True, GameCrash), (True, False, GameCrash), (True, True, LaunchDeath)):
            ctx.KNOWN_CRASHES = {"": set(), "client": set()}
            ctx._next_crash_check = 0.0
            ctx.pending_launches[""]["launcher"].proton_log.write_text(
                "00f4:err:winediag:nodrv_CreateWindow\n" if explained else "fsync: up and running.\n")
            saved = ctx.pending_launches.pop("") if not pending else None
            ctx.crash_report = Mock(return_value="report")
            with self.assertRaises(GameCrash if expected is GameCrash else LaunchDeath) as raised:
                ctx.check_for_crash()
            self.assertIs(type(raised.exception), expected)
            if saved:
                ctx.pending_launches[""] = saved

    def test_the_result_carries_and_prints_each_relaunch(self):
        record = dict(time="22:01:08", game="host", signature="skse64_loader.log: Launching SkyrimSE.exe failed (731)",
                      logs="/runs/x/launch-death-host-220108")
        ctx = Mock(launch_deaths=[dict(record, time="earlier")])
        ctx.command_duo = Mock(side_effect=lambda args: ctx.launch_deaths.append(record))
        ctx.duo_games_running = Mock(return_value=False)
        ctx.duo_lock.return_value.role = "holder"
        ctx.duo_lock.return_value.take_kept.return_value = False
        ctx.games, ctx.host.control = (), self.root
        flow = SimpleNamespace(name="elder-scroll", fixture="loaded", tags=(), rounds=None, cell="", save="")
        with patch.object(suite, "loaded_result", return_value=FlowResult("elder-scroll", 0, [], None, {})):
            result = suite.play_shared(ctx, flow, self.root, None, last=True)[0]
        self.assertEqual(result.launch_deaths, [record])
        printed = io.StringIO()
        with redirect_stdout(printed):
            suite.report(result)
        self.assertIn("relaunched  22:01:08 host died in Wine's start-up: skse64_loader.log: Launching SkyrimSE.exe "
                      "failed (731) (logs /runs/x/launch-death-host-220108)", printed.getvalue())
        self.ctx.registry = Mock(get=Mock(return_value=SimpleNamespace(rounds=None, fixture="loaded")))
        self.ctx.git_head = Mock(return_value="abcd")
        own_history(self)
        result.directory = self.root
        self.ctx.record_flow_history(result)
        self.assertEqual(json.loads((self.root / "result.json").read_text())["launch_deaths"], [record])
        args = argparse.Namespace(command="run", names=("elder-scroll",), tag=None, repeat=1, shuffle=False, seed=None,
                                  offline=False, dry_run=False)
        with patch.object(suite, "select", return_value=[flow]), patch.object(suite, "run_one", return_value=result), \
                redirect_stdout(printed):
            suite.execute(self.ctx, args)
        self.assertIn("1 passed, 0 failed, 0 inconclusive, 1 launches relaunched after dying in Wine's start-up",
                      printed.getvalue())


if __name__ == "__main__":
    unittest.main()
