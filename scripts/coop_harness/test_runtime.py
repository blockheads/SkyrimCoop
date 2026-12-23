"""The two games' files, environment, launch and exit, without Skyrim."""
import argparse
import contextlib
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, Mock, patch

from coop_harness import Session
from coop_harness.common import PAIR, WINDOWS
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.game import Game
from coop_harness.pairs import first_display
from coop_harness.offline import Failed, polls


class GameRuntime(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    @unittest.skipIf(WINDOWS, "isolated Linux test-game asset links")
    def test_test_game_logs_never_write_through_links_into_the_steam_install(self):
        from coop_harness import runtime
        with tempfile.TemporaryDirectory() as temp:
            source, game = Path(temp) / "steam", Path(temp) / "game"
            (source / "Data").mkdir(parents=True)
            game.mkdir()
            (source / "Debug.log").write_text("the player's log")
            (source / "Logs").mkdir()
            (game / "Debug.log").symlink_to(source / "Debug.log")
            (game / "Logs").symlink_to(source / "Logs", target_is_directory=True)
            with patch.multiple(runtime, STEAM_GAME=source, GAME=game), \
                 patch.object(runtime, "game_executable", return_value=source / "SkyrimSE.exe"), \
                 patch.object(self.session, "copy_if_changed"), \
                 patch.object(self.session, "stage_skse_scripts"), \
                 patch.object(self.session, "instance_users", return_value=[]):
                self.session.ensure_duo_game()
                self.session.ensure_duo_game()
            self.assertFalse((game / "Debug.log").is_symlink())
            self.assertFalse((game / "Logs").is_symlink())
            (game / "Debug.log").write_text("Bethesda writes its log")
            (game / "Logs").mkdir()
            (game / "Logs" / "ours.log").write_text("test log")
            self.assertEqual((source / "Debug.log").read_text(), "the player's log")
            self.assertEqual(list((source / "Logs").iterdir()), [])

    def test_games_own_paths_connections_and_do_not_change_one_another(self):
        session = self.session
        self.assertNotEqual(session.host.control, session.guest.control)
        self.assertNotEqual(session.host.prefix, session.guest.prefix)
        self.assertEqual((session.host.display, session.guest.display), (f":{first_display(PAIR)}", f":{first_display(PAIR) + 1}"))
        session.host.rpc_connections["host"] = [None, Mock(), Mock()]
        session.guest.rpc_connections["guest"] = [None, Mock(), Mock()]
        session.host.held_buttons.add("right")
        self.assertFalse(session.guest.held_buttons)
        session.host.close()
        self.assertTrue(session.guest.rpc_connections)
        with self.assertRaisesRegex(ValueError, "different session"):
            session.game(Game(""))

    def test_package_prefix_uses_its_game_install_and_can_skip_bundled_start(self):
        with tempfile.TemporaryDirectory() as directory:
            install = Path(directory) / "game"
            install.mkdir()
            for name in ("Skyrim_Default.ini", "Low.ini"):
                (install / name).write_text("[General]\n")
            game = Game("", install=install, prefix=Path(directory) / "prefix", display=":99")
            if WINDOWS:  # not the user's own My Games
                game.my_games = Path(directory) / "My Games"
            game.my_games.mkdir(parents=True)
            self.session.host = game
            self.session.games = (game, self.session.guest)
            self.session.enable_bundled_start = Mock()
            self.session.install_native_xaudio = Mock()
            self.session.prepare_prefix(bundled_start=False)
            self.session.enable_bundled_start.assert_not_called()
            self.assertIn("bShowTutorials=0", (game.my_games / "Skyrim.ini").read_text())
            self.session.prepare_prefix()
            self.session.enable_bundled_start.assert_called_once_with(None, _game=game)

    def test_fresh_prefix_has_seen_the_anniversary_prompt(self):
        """The main menu queues the AE freebies box while bFreebiesSeen:General is 0; `coc` then takes the empty,
        unanswerable box into the world (docs/re/systems/message-boxes.md)."""
        with tempfile.TemporaryDirectory() as directory:
            install = Path(directory) / "game"
            install.mkdir()
            for name in ("Skyrim_Default.ini", "Low.ini"):
                (install / name).write_text("[General]\n")
            game = Game("", install=install, prefix=Path(directory) / "prefix", display=":99")
            if WINDOWS:
                game.my_games = Path(directory) / "My Games"
            game.my_games.mkdir(parents=True)
            self.session.host = game
            self.session.games = (game, self.session.guest)
            self.session.install_native_xaudio = Mock()
            self.session.prepare_prefix(bundled_start=False)
            self.session.install_native_xaudio.assert_called_once_with(_game=game)  # every launch prepares it
            prefs = (game.my_games / "SkyrimPrefs.ini").read_text()
            self.assertIn("bFreebiesSeen=1", prefs[prefs.index("[General]"):])

    def test_status_rejects_stale_files_and_uses_each_games_control_path(self):
        with tempfile.TemporaryDirectory() as directory:
            self.session.host.control = Path(directory)
            self.session.host.rpc = Mock(return_value=None)
            (Path(directory) / "status.json").write_text(json.dumps({"heartbeat_ms": 1}))
            self.assertIsNone(self.session.host.read_status())
            self.session.guest.rpc = Mock(return_value={"ok": True, "status": {"guest": True}})
            self.assertEqual(self.session.guest.read_status(), {"guest": True})

    def test_an_actor_and_session_id_coexist_on_direct_and_wrapped_heartbeats(self):
        ctx = self.session
        player = dict(has_3d=True, position=[2, 3, 4], health=89, character_state=1, equipped=[91])
        status = dict(session=dict(world_ready=True), player=player, player_id=2, game=dict(cursor=[50, 60]),
                      menus=["HUD Menu"], line=dict(online=True))
        for reply in (dict(status, ok=True), dict(ok=True, status=status)):
            ctx.guest.rpc = Mock(return_value=reply)
            self.assertEqual(ctx.local_player("guest"), player)
            self.assertEqual(ctx.guest.read_status()["player_id"], 2)
            self.assertEqual(ctx.game_state("guest"), dict(cursor=[50, 60], online=True, main_menu=False))
            self.assertEqual(status["game"], dict(cursor=[50, 60]))
        ctx.guest.rpc.return_value = dict(ok=True, player_id=0, menus=["Main Menu"], line=dict(online=False))
        self.assertEqual(ctx.local_player("guest"), {})
        self.assertEqual(ctx.game_state("guest"), dict(online=False, main_menu=True))
        ctx.guest.read_status = Mock(return_value=None)
        self.assertNotIn("online", ctx.game_state("guest"))
        self.assertNotIn("main_menu", ctx.game_state("guest"))

    def test_input_requires_a_loaded_actor_and_explicit_camera_and_animation_readings(self):
        ctx = self.session
        actor = dict(has_3d=True, equipping=False, unequipping=False)
        ready = dict(session=dict(world_ready=True), player_id=0, player=actor, menus=["HUD Menu", "LoadWaitSpinner"])
        ctx.host.read_status = Mock(return_value=dict(ready, kill_camera=False))
        self.assertTrue(ctx.takes_input("host"))
        self.assertTrue(ctx.hands_settled("host"))
        for bad in (None, ready, dict(ready, kill_cam=False), dict(ready, kill_camera=True),
                    dict(ready, kill_camera=False, menus=["HUD Menu", "Fader Menu"]),
                    dict(ready, kill_camera=False, menus=None), dict(ready, kill_camera=False, player=None)):
            ctx.host.read_status.return_value = bad
            self.assertFalse(ctx.takes_input("host"), bad)
        for busy in (None, dict(has_3d=True), dict(actor, equipping=True), dict(actor, unequipping=True)):
            ctx.host.read_status.return_value = dict(ready, player=busy)
            self.assertFalse(ctx.hands_settled("host"), busy)

    def test_replay_refusals_include_rotated_logs(self):
        from coop_harness.common import log_time
        with tempfile.TemporaryDirectory() as directory:
            paths = {game: Path(directory) / (game or "host") for game in ("", "client")}
            paths = {game: path.with_suffix(".log") for game, path in paths.items()}
            self.session.plugin_log = lambda game: paths[game]
            paths["client"].with_name("client.1.log").write_text(
                "[2026-10-30 15:00:00.000] [debug] Copy FF001234 refused replayed action 7F8E3 'IdleStopInstant' (weapon state 0)\n")
            line = self.session.replay_refusals_line(log_time("2026-10-30 14:59:59.000"))
            self.assertIn("client FF001234 IdleStopInstant x1", line)
            self.assertFalse(self.session.replay_refusals_line(log_time("2026-10-30 15:00:01.000")))

    @unittest.skipIf(WINDOWS, "network namespaces")
    def test_the_stand_in_host_runs_where_the_hosts_game_runs(self):
        # PR 186: the duo's user puts both games in CLIENT_NETNS; a stand-in outside it was never reached.
        session = self.session
        with patch.object(type(session), "ensure_client_netns"), patch.object(type(session), "instance_user", return_value="coop2"):
            prefix = session.peer_namespace()
        self.assertEqual(prefix[:6], ["sudo", "-n", "ip", "netns", "exec", "coop2"])
        self.assertIn(f"--reuid={os.getuid()}", prefix)
        with patch.object(type(session), "instance_user", return_value=None):
            self.assertEqual(session.peer_namespace(), [])

    def test_stand_in_host_uses_the_bound_port_and_reaps_bad_announcements(self):
        from coop_harness.objects import StandInHost
        for line, port in (("listening 47312\n", 47312), ("", None), ("listening 0", None),
                           ("listening 65536", None), ("listening busy", None), ("failed 47312", None)):
            ctx = Mock(failure=Failed)
            with self.subTest(line=line), patch("coop_harness.objects.subprocess.Popen") as spawn:
                process = spawn.return_value
                process.stdout.readline.return_value = line
                process.poll.return_value = None
                if port:
                    with StandInHost(ctx, "full") as bound:
                        self.assertEqual(bound, port)
                        process.terminate.assert_not_called()
                else:
                    with self.assertRaisesRegex(Failed, "loopback port"):
                        with StandInHost(ctx, "full"):
                            self.fail("accepted a malformed announcement")
                ctx.run_peer.assert_called_once_with("host", "--refuse", "full")
                spawn.assert_called_once_with(ctx.run_peer.return_value, stdout=subprocess.PIPE, text=True,
                                              start_new_session=True)
                process.terminate.assert_called_once_with()
                process.wait.assert_called_once_with()
                process.stdout.close.assert_called_once_with()

    def test_a_stand_in_host_that_quit_did_not_answer_the_guest(self):
        # One built before a change to the greeting left the guest waiting until its join timed out.
        from coop_harness.objects import StandInHost
        with patch("coop_harness.objects.subprocess.Popen") as spawn:
            spawn.return_value.stdout.readline.return_value = "listening 47312\n"
            spawn.return_value.poll.return_value = 1
            with self.assertRaisesRegex(Inconclusive, "coop_peer"), StandInHost(Mock(), "full"):
                pass

    def test_a_stand_in_host_that_fails_to_start_is_reaped(self):
        from coop_harness.objects import StandInHost
        started, real_popen = [], subprocess.Popen

        def popen(*args, **kwargs):  # a peer interrupted (Ctrl+C) before it says it listens
            process = real_popen([sys.executable, "-c", "import time; time.sleep(60)"], **kwargs)
            started.append(process)
            cleanup.enter_context(process)
            cleanup.callback(process.kill)  # clean up even if the assertion below fails
            cleanup.enter_context(patch.object(process.stdout, "readline", side_effect=KeyboardInterrupt))
            return process

        with contextlib.ExitStack() as cleanup, patch.object(self.session, "run_peer", return_value=[]), \
                patch("coop_harness.objects.subprocess.Popen", side_effect=popen):
            with self.assertRaises(KeyboardInterrupt):
                with StandInHost(self.session, "full"):
                    self.fail("entered without a port")
            self.assertIsNotNone(started[0].returncode)
            self.assertTrue(started[0].stdout.closed)

    @unittest.skipIf(WINDOWS, "game users and ACLs")
    def test_the_games_user_can_write_my_games_this_user_creates(self):
        # A fresh worktree's My Games was this user's only: SKSE (run as coop2) could not log, CrashLogger failed to load.
        session = self.session
        with tempfile.TemporaryDirectory() as temp:
            game = Game("", install=Path(temp) / "game", prefix=Path(temp) / "prefix-host")
            (game.prefix / "pfx/drive_c/users/steamuser").mkdir(parents=True)
            (game.install).mkdir()
            (game.install / "Skyrim_Default.ini").write_text("[General]\n")
            (game.install / "Low.ini").write_text("[Display]\n")
            session.games = (game, session.guest)
            session.host = game
            calls = []
            with patch.object(session, "instance_user", return_value="coop2"), patch.object(session, "own_prefix"), \
                 patch.object(session, "sudo", side_effect=lambda *command: calls.append(command)), \
                 patch.object(session, "enable_bundled_start"), patch.object(session, "install_native_xaudio"):
                with contextlib.suppress(Exception):  # the rest of the preparation is not this test's
                    session.prepare_prefix(_game=game)
            self.assertIn(("setfacl", "-R", "-m", "u:coop2:rwX,d:u:coop2:rwX", str(game.my_games)), calls)

    @unittest.skipIf(WINDOWS, "Wine audio drivers")
    def test_games_run_as_another_user_play_to_the_null_audio_device(self):
        # dive-*, copy-ends-voice-line: with no audio driver Skyrim queues voice lines that never start.
        session = self.session
        with patch.object(session, "instance_user", return_value="coop2"), patch.object(session, "shown", return_value=True), \
             patch.dict("os.environ", {"WINEDLLOVERRIDES": "dxgi=n"}):
            for game in (session.host, session.guest):
                env = session.game_env(_game=game)
                overrides = env["WINEDLLOVERRIDES"].split(";")
                self.assertIn("winepulse.drv=d", overrides)
                self.assertNotIn("winealsa.drv=d", overrides)
                self.assertIn("dxgi=n", overrides)
                config = Path(env["ALSA_CONFIG_PATH"])
                self.assertIn("pcm.!default { type null }", config.read_text())
                self.assertTrue(config.stat().st_mode & 0o004)

    @unittest.skipIf(WINDOWS, "Wine's logging")
    def test_both_games_launch_with_wines_errors_and_process_ends_on_and_its_fixmes_off(self):
        # A game that dies in Wine's start-up (SKSE's loader: `failed (731)`) leaves its reason in proton.log.
        session = self.session
        for user in ("coop2", None):
            with patch.object(session, "instance_user", return_value=user), patch.object(session, "shown", return_value=True), \
                 patch.dict("os.environ"):
                os.environ.pop("WINEDEBUG", None)
                for game in (session.host, session.guest):
                    env = session.game_env(_game=game)
                    self.assertEqual(env["WINEDEBUG"], "err+all,fixme-all,+process,SkyrimSE.exe:-process")
                    if user:  # another user's game gets it through sudo's env
                        with patch.object(session, "ensure_client_netns"), patch.object(session, "user_bus", return_value="bus"):
                            command = session.as_instance_user(["proton"], env, _game=game)
                        self.assertIn("WINEDEBUG=err+all,fixme-all,+process,SkyrimSE.exe:-process", command)
        with patch.dict("os.environ", {"WINEDEBUG": "+loaddll"}), patch.object(session, "shown", return_value=True):
            self.assertEqual(session.game_env(_game=session.host)["WINEDEBUG"], "+loaddll")

    @unittest.skipIf(WINDOWS, "sudo")
    def test_no_secret_reaches_sudos_logged_command_line(self):
        session = self.session
        secrets = {"DASHSCOPE_API_KEY": "sk-1", "CLAUDE_CODE_MESSAGING_TOKEN": "t", "GH_TOKEN": "g",
                   "ANTHROPIC_BASE_URL": "u", "DB_PASSWORD": "p", "aws_secret_access_key": "a"}
        with patch.object(session, "instance_user", return_value="coop2"), patch.object(session, "ensure_client_netns"), \
             patch.object(session, "user_bus", return_value="bus"):
            for game in (session.host, session.guest):
                command = session.as_instance_user(["proton"], {**secrets, "STEAM_COMPAT_DATA_PATH": "/p"}, _game=game)
                self.assertFalse([part for part in command if part.split("=")[0] in secrets], command)
                self.assertIn("STEAM_COMPAT_DATA_PATH=/p", command)

    @unittest.skipIf(WINDOWS, "Wine audio drivers")
    def test_games_run_as_this_user_keep_their_audio(self):
        session = self.session
        with patch.object(session, "instance_user", return_value=None), patch.object(session, "shown", return_value=True), \
             patch.dict("os.environ", {"WINEDLLOVERRIDES": "dxgi=n"}):
            os.environ.pop("ALSA_CONFIG_PATH", None)
            env = session.game_env(_game=session.host)
        self.assertEqual(env["WINEDLLOVERRIDES"].split(";")[0], "dxgi=n")
        self.assertNotIn("winepulse.drv=d", env["WINEDLLOVERRIDES"])
        self.assertNotIn("ALSA_CONFIG_PATH", env)

    @unittest.skipIf(WINDOWS, "Wine DLL overrides")
    def test_games_run_microsofts_xaudio_unless_asked_for_the_builtin(self):
        session = self.session
        with patch.object(session, "instance_user", return_value=None), patch.object(session, "shown", return_value=True):
            for environ, expected in (({}, "xaudio2_7=n"), ({"WINEDLLOVERRIDES": "dxgi=n"}, "dxgi=n;xaudio2_7=n"),
                                      ({"WINEDLLOVERRIDES": "xaudio2_7=b"}, "xaudio2_7=b")):
                with patch.dict("os.environ", environ):
                    if not environ:
                        os.environ.pop("WINEDLLOVERRIDES", None)
                    os.environ.pop("COOP_BUILTIN_XAUDIO", None)
                    self.assertEqual(session.game_env(_game=session.host)["WINEDLLOVERRIDES"], expected)
            with patch.dict("os.environ", {"COOP_BUILTIN_XAUDIO": "1", "WINEDLLOVERRIDES": "dxgi=n"}):
                self.assertEqual(session.game_env(_game=session.host)["WINEDLLOVERRIDES"], "dxgi=n")

    @unittest.skipIf(WINDOWS, "Wine prefixes")
    def test_a_prefix_gets_microsofts_xaudio_once_and_again_if_replaced(self):
        from coop_harness import runtime
        session = self.session
        dll = b"MZ microsoft xaudio2_7"
        with tempfile.TemporaryDirectory() as temp:
            cache, prefix = Path(temp) / "cache", Path(temp) / "prefix"
            cache.mkdir()
            (cache / "xaudio2_7.dll").write_bytes(dll)
            system32 = prefix / "pfx/drive_c/windows/system32"
            system32.mkdir(parents=True)
            (system32 / "xaudio2_7.dll").write_bytes(b"MZ Wine builtin DLL")
            ran = []
            with patch.multiple(runtime, XAUDIO_CACHE=cache, XAUDIO_SHA256=hashlib.sha256(dll).hexdigest()), \
                 patch.object(session.host, "prefix", prefix), \
                 patch.object(session, "instance_user", return_value=None), \
                 patch.object(session, "instance_runtime", return_value=Path("/runtime")), \
                 patch.dict("os.environ", {}), \
                 patch.object(runtime.subprocess, "run",
                              side_effect=lambda command, **kw: ran.append(command) or Mock(returncode=0)):
                os.environ.pop("COOP_BUILTIN_XAUDIO", None)
                self.assertTrue(session.install_native_xaudio(_game=session.host))
                self.assertEqual((system32 / "xaudio2_7.dll").read_bytes(), dll)
                self.assertEqual(ran[-1][-3:], ["regsvr32", "/s", "xaudio2_7.dll"])
                self.assertFalse(session.install_native_xaudio(_game=session.host))  # recognised by its hash
                self.assertEqual(len(ran), 1)
                (system32 / "xaudio2_7.dll").write_bytes(b"MZ Wine builtin DLL")  # Proton put its own back
                self.assertTrue(session.install_native_xaudio(_game=session.host))
                self.assertEqual(len(ran), 2)
                (system32 / "xaudio2_7.dll").write_bytes(b"MZ Wine builtin DLL")
                with patch.dict("os.environ", {"COOP_BUILTIN_XAUDIO": "1"}):
                    self.assertFalse(session.install_native_xaudio(_game=session.host))
                self.assertEqual((system32 / "xaudio2_7.dll").read_bytes(), b"MZ Wine builtin DLL")

    @unittest.skipIf(WINDOWS, "Wine prefixes")
    def test_a_missing_xaudio_download_fails_the_launch_and_says_how_to_go_on(self):
        from coop_harness import runtime
        session = self.session
        with tempfile.TemporaryDirectory() as temp, \
             patch.multiple(runtime, XAUDIO_CACHE=Path(temp) / "cache"), \
             patch.object(runtime.subprocess, "run", return_value=Mock(returncode=6, stderr="Could not resolve host")):
            with self.assertRaisesRegex(TestFailure, r"XAudio2_7 is missing and could not be downloaded \(Could not "
                                                     r"resolve host\): https://download\.microsoft\.com/.*"
                                                     r"COOP_BUILTIN_XAUDIO=1"):
                session.native_xaudio()

    def test_set_ini_writes_crlf_once_and_keeps_its_size(self):
        from coop_harness.utilities import set_ini
        with tempfile.TemporaryDirectory() as tmp:
            ini = Path(tmp) / "SkyrimPrefs.ini"
            # Blank lines an older write doubled (\r\r\n read back as two lines) shrink to one.
            ini.write_bytes(b"[General]\r\n\r\n\r\n\r\nsLanguage=ENGLISH\r\n\r\n\r\n[Display]\r\niSize W=1\r\n")
            set_ini(ini, {"Display": {"iSize W": "960"}, "General": {"bFreebiesSeen": "1"}})
            first = ini.read_bytes()
            set_ini(ini, {"Display": {"iSize W": "960"}, "General": {"bFreebiesSeen": "1"}})
            self.assertEqual(ini.read_bytes(), first)
            self.assertNotIn(b"\r\r\n", first)
            self.assertEqual(first, b"[General]\r\n\r\nsLanguage=ENGLISH\r\n\r\nbFreebiesSeen=1\r\n[Display]\r\n"
                                    b"iSize W=960\r\n")

    def test_the_users_inis_come_back_as_they_were_after_a_run(self):
        from coop_harness.utilities import keep_files, restore_files
        with tempfile.TemporaryDirectory() as tmp:
            folder, kept = Path(tmp) / "My Games", Path(tmp) / "user-inis"
            folder.mkdir()
            (folder / "SkyrimPrefs.ini").write_text("[General]\nbFreebiesSeen=0\n")
            names = ("Skyrim.ini", "SkyrimPrefs.ini")
            keep_files(folder, names, kept)
            (folder / "SkyrimPrefs.ini").write_text("[General]\nbFreebiesSeen=1\n")
            (folder / "Skyrim.ini").write_text("test")
            keep_files(folder, names, kept)  # a second launch keeps the first copy, the user's
            restore_files(folder, names, kept)
            self.assertEqual((folder / "SkyrimPrefs.ini").read_text(), "[General]\nbFreebiesSeen=0\n")
            self.assertFalse((folder / "Skyrim.ini").exists(), "a file the user did not have goes again")
            self.assertFalse(kept.exists())

    def test_quit_recipe_fails_on_a_crash_even_after_the_process_exits(self):
        from coop_harness.actions import quit
        session = self.session
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            crash = directory / "crash-new.log"
            crash.write_text("VM teardown crash")
            session.check_prerequisites = Mock()
            session.new_run_dir = Mock(return_value=directory / "evidence")
            (directory / "evidence").mkdir()
            session.launch = Mock()
            session.wait_for = Mock(side_effect=polls(1))
            session.prefix_processes = Mock(return_value=[])
            session.game_process = Mock(return_value=999999999)
            session.game_exited = Mock(return_value=True)
            session.stop_game = Mock(return_value=True)
            session.collect_logs = Mock()
            crashed = False
            session.crash_logs = Mock(side_effect=lambda _: [crash] if crashed else [])

            def confirm(*args, **kwargs):
                nonlocal crashed
                crashed = True

            with patch.object(quit, "quit_to_desktop", side_effect=confirm):
                with self.assertRaisesRegex(TestFailure, "Quit crashed"):
                    quit.reproduce(session, argparse.Namespace(runs=1), main_menu=True, game=session.host)
            session.stop_game.assert_called_once_with(_game=session.host)
            self.assertTrue((directory / "evidence" / crash.name).exists())

    def quit_fixture(self, directory):
        session = self.session
        session.check_prerequisites = Mock()
        session.new_run_dir = Mock(return_value=directory)
        session.launch = Mock()
        session.prefix_processes = Mock(return_value=[])
        session.game_process = Mock(return_value=999999999)
        session.game_exited = Mock(return_value=True)
        session.crash_logs = Mock(return_value=[])
        session.stop_game = Mock(return_value=True)
        session.collect_logs = Mock()

        session.wait_for = Mock(side_effect=polls(1))
        return session

    def test_quit_recipe_preserves_games_already_running(self):
        from coop_harness.actions import quit
        with tempfile.TemporaryDirectory() as tmp:
            session = self.quit_fixture(Path(tmp))
            session.prefix_processes = Mock(side_effect=lambda *, _game: [123] if _game is session.guest else [])
            session.launch.side_effect = session.failure("The test Skyrim is already running")
            with patch.object(quit, "quit_to_desktop"), self.assertRaisesRegex(TestFailure, "already running"):
                quit.reproduce(session, argparse.Namespace(runs=1), main_menu=True, game=session.host)
            session.launch.assert_not_called()
            session.stop_game.assert_not_called()
            session.check_prerequisites.assert_not_called()

    def test_quit_recipe_does_not_pass_when_the_platform_reports_skyrim_alive(self):
        from coop_harness.actions import quit
        with tempfile.TemporaryDirectory() as tmp:
            session = self.quit_fixture(Path(tmp))
            session.game_exited.return_value = False
            with patch.object(quit, "quit_to_desktop"), self.assertRaisesRegex(TestFailure, "Timed out"):
                quit.reproduce(session, argparse.Namespace(runs=1), main_menu=True, game=session.host)
            session.game_exited.assert_called_once_with(session.host.name, 999999999)

    def test_quit_recipe_checks_unclassified_windows_crash_logs_before_cleanup(self):
        from coop_harness.actions import quit
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            session = self.quit_fixture(directory / "evidence")
            (directory / "evidence").mkdir()
            session.host.my_games = directory / "Documents"
            crashes = session.host.my_games / "SKSE"
            crashes.mkdir(parents=True)
            crash = crashes / "crash-new.log"
            with patch.object(quit, "quit_to_desktop", side_effect=lambda *args, **kwargs: crash.write_text("VM teardown crash")), \
                    self.assertRaisesRegex(TestFailure, "Quit crashed"):
                quit.reproduce(session, argparse.Namespace(runs=1), main_menu=True, game=session.host)
            self.assertTrue((directory / "evidence" / crash.name).exists())

    def test_windows_quit_tracks_the_recorded_process_identity(self):
        with patch.dict(sys.modules, {"_winapi": Mock()}):
            from coop_harness.windows import WindowsRuntime
        context = Mock()
        context.recorded_process.return_value = Mock(pid=123)
        self.assertFalse(WindowsRuntime.game_exited(context, "", 123))
        context.recorded_process.return_value = None
        self.assertTrue(WindowsRuntime.game_exited(context, "", 123))
        context.recorded_process.return_value = Mock(pid=456)
        self.assertTrue(WindowsRuntime.game_exited(context, "", 123))

    @unittest.skipUnless(sys.platform == "linux", "Linux process adapter")
    def test_linux_quit_distinguishes_a_live_process_from_an_exited_one(self):
        import os
        self.assertFalse(self.session.game_exited("", os.getpid()))
        self.assertTrue(self.session.game_exited("", 999999999))

    def test_quit_recipe_fails_if_its_game_cannot_be_stopped(self):
        from coop_harness.actions import quit
        with tempfile.TemporaryDirectory() as tmp:
            session = self.quit_fixture(Path(tmp))
            session.stop_game.return_value = False
            with patch.object(quit, "quit_to_desktop"), self.assertRaisesRegex(TestFailure, "could not stop"):
                quit.reproduce(session, argparse.Namespace(runs=1), main_menu=True, game=session.host)


class DuoPlugins(unittest.TestCase):
    """--plugins: the bundled mods a duo loads, written into each game's load order before the start room."""

    def test_plugins_parse_in_master_order(self):
        from coop_harness.common import MOD_PLUGINS, duo_plugins
        self.assertEqual(duo_plugins(argparse.Namespace(plugins=f"{MOD_PLUGINS[1]}, {MOD_PLUGINS[0].upper()}")), list(MOD_PLUGINS))
        self.assertEqual(duo_plugins(argparse.Namespace(plugins="")), [])
        self.assertEqual(duo_plugins(argparse.Namespace(plugins=MOD_PLUGINS[1])), list(MOD_PLUGINS))  # its master too
        self.assertIsNone(duo_plugins(argparse.Namespace()))  # a game restarted alone keeps its mods
        with self.assertRaises(SystemExit):
            duo_plugins(argparse.Namespace(plugins="Other.esp"))

    def test_load_order_gets_the_mods_or_drops_them(self):
        from coop_harness.common import BUNDLED_START, MOD_PLUGINS
        with tempfile.TemporaryDirectory() as folder:
            order = Path(folder) / "Plugins.txt"
            order.write_text(f"*Mine.esp\n*{MOD_PLUGINS[1]}\n")
            game = Mock(install=Path(folder))
            (Path(folder) / "Data").mkdir()
            session = Session()
            self.addCleanup(session.close)
            with patch.object(Session, "game", return_value=game), patch.object(Session, "load_order_file", return_value=order), \
                    patch("coop_harness.runtime.WINDOWS", False):
                session.enable_bundled_start(list(MOD_PLUGINS))
                self.assertEqual(order.read_text().splitlines(), ["*Mine.esp", *[f"*{m}" for m in MOD_PLUGINS], f"*{BUNDLED_START}"])
                session.enable_bundled_start(None)
                self.assertEqual(order.read_text().splitlines(), ["*Mine.esp", *[f"*{m}" for m in MOD_PLUGINS], f"*{BUNDLED_START}"])
                session.enable_bundled_start([])
                self.assertEqual(order.read_text().splitlines(), ["*Mine.esp", f"*{BUNDLED_START}"])
            order.write_text(f"*Mine.esp\n*{MOD_PLUGINS[1]}\n")
            with patch.object(Session, "game", return_value=game), patch.object(Session, "load_order_file", return_value=order), \
                    patch("coop_harness.runtime.WINDOWS", True):  # the player's own file: their mods stay
                session.enable_bundled_start([])
                self.assertEqual(order.read_text().splitlines(), ["*Mine.esp", f"*{MOD_PLUGINS[1]}", f"*{BUNDLED_START}"])


class LoadMenu(unittest.TestCase):
    """load_latest_from_menu against a fake System page: E steps it through its states."""
    def load(self, first_state, saves):
        from coop_harness.actions.join import JoinActions
        state = {"now": 0}
        def tap(_, key):
            if key == 0x12:
                state["now"] = {0: first_state, 17: 1, 1: 2}[state["now"]]
        def menu_var(_, __, path):
            if path.endswith("iCurrentTab"):
                return 2
            if path.endswith("iCurrentState"):
                return state["now"]
            if path.endswith("selectedIndex"):
                return 0
            if path.endswith("entryList.length"):
                return 1
            return "$LOAD"
        ctx = MagicMock()
        ctx.failure = Failed
        ctx.game.return_value.my_games = saves.parent
        ctx.menus.return_value = ["Journal Menu"]
        ctx.menu_var.side_effect, ctx.tap_key.side_effect, ctx.wait_for.side_effect = menu_var, tap, polls(1)
        JoinActions.load_latest_from_menu(ctx, "")
        return state["now"]

    def saves(self, root):
        saves = Path(root) / "Saves"
        saves.mkdir()
        for name in ("Quicksave0.ess", "Quicksave0.skse"):
            (saves / name).touch()
        return saves

    def test_the_character_list_leads_to_the_saves(self):
        with tempfile.TemporaryDirectory() as root:
            self.assertEqual(self.load(17, self.saves(root)), 2)

    def test_a_game_going_straight_to_its_saves_still_loads(self):
        with tempfile.TemporaryDirectory() as root:
            self.assertEqual(self.load(1, self.saves(root)), 2)


class UiAssetsTests(unittest.TestCase):
    """The folder the games load their panels from: the duo's user must be able to read it."""

    def locate(self, user, unreadable):
        from coop_harness import runtime
        session = Mock(spec=[])
        session.game = Mock(return_value=None)
        session.instance_user = Mock(return_value=user)
        with patch.object(runtime.subprocess, "run", return_value=Mock(returncode=int(unreadable))) as checked:
            return runtime.Runtime.ui_assets(session), checked.call_count

    def test_a_readable_repo_is_used_in_place(self):
        from coop_harness import runtime
        self.assertEqual(self.locate("coop2", False), (runtime.UI_SOURCE, 1))

    def test_a_worktree_in_a_private_home_uses_the_deployed_copy(self):
        from coop_harness import runtime
        self.assertEqual(self.locate("coop2", True)[0], runtime.PLUGINS.resolve() / "SkyrimCoop/ui")

    def test_no_separate_user_reads_the_repo(self):
        from coop_harness import runtime
        self.assertEqual(self.locate(None, True), (runtime.UI_SOURCE, 0))


class LocalPaths(unittest.TestCase):
    """scripts/local_paths.py: the environment, then ~/.config/skyrimcoop/paths.env, then Steam's default."""
    SCRIPT = Path(__file__).resolve().parent.parent / "local_paths.py"

    def value(self, home, name, **env):
        environment = {key: value for key, value in os.environ.items()
                       if key not in ("SKYRIM_STEAM_LIBRARY", "SKYRIM_STEAM_GAME_DIR", "IDA_DIR", "COOP_DUO_USER")}
        # USERPROFILE: Windows' home for Path.home()
        result = subprocess.run([sys.executable, str(self.SCRIPT), name],
                                env={**environment, "HOME": home, "USERPROFILE": home, **env},
                                capture_output=True, text=True)
        return result.stdout.strip() if result.returncode == 0 else None

    def test_precedence(self):
        with tempfile.TemporaryDirectory() as home:
            default = (r"C:\Program Files (x86)\Steam\steamapps\common" if WINDOWS
                       else f"{home}/.local/share/Steam/steamapps/common")
            self.assertEqual(self.value(home, "SKYRIM_STEAM_GAME_DIR"), str(Path(default) / "Skyrim Special Edition"))
            self.assertIsNone(self.value(home, "IDA_DIR"))
            config = Path(home) / ".config/skyrimcoop/paths.env"
            config.parent.mkdir(parents=True)
            config.write_text("# a comment\nSKYRIM_STEAM_LIBRARY=/lib\nIDA_DIR=\"/ida\"\nCOOP_DUO_USER=coop2\n")
            self.assertEqual(self.value(home, "SKYRIM_STEAM_GAME_DIR"), str(Path("/lib") / "Skyrim Special Edition"))
            self.assertEqual(self.value(home, "IDA_DIR"), "/ida")
            self.assertEqual(self.value(home, "IDA_DIR", IDA_DIR="/env"), "/env")
            self.assertEqual(self.value(home, "COOP_DUO_USER"), "coop2")
            # Set but empty still wins over the file (package_check.py clears the duo's user).
            self.assertEqual(self.value(home, "COOP_DUO_USER", COOP_DUO_USER=""), "")
