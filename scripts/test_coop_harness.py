"""Harness ownership, selection, checkpoints and failure cleanup, without Skyrim."""
import argparse
import contextlib
import copy
import csv
import hashlib
import io
import json
import os
import re
import subprocess
import signal
import time
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest.mock import MagicMock, Mock, patch

from coop_harness import Session
from coop_harness.actions.actors import ActorsActions
from coop_harness.actions.combat import CombatActions
from coop_harness.actions.physics import PhysicsActions
from coop_harness.common import PAIR, ROOT, WINDOWS
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.game import Game
from coop_harness.pairs import first_display
from coop_harness.registry import Registry
from coop_harness.checks import combat, dialogue, population
from coop_harness.actions import arrival, carry, pickup
from coop_harness.source_tags import FILE_TAGS, FOLDER_TAGS, PATTERN_TAGS, tags_for
from coop_harness.test_join_world import KEPT, heartbeat
from coop_harness.test_lock_orders import status as lock_status


class Harness(unittest.TestCase):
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

    def test_a_menu_takes_a_pick_only_once_its_speaker_is_quiet_and_the_swf_allows(self):
        # The guest's menu at the copy's greeting end (2026-11-29, dialogue.md "A press after a line's end").
        session = self.session
        states = [({'speaker_talking': True, 'swf': {'state': 1, 'allow_progress': 1}}, False),
                  ({'speaker_talking': False, 'swf': {'state': 1, 'allow_progress': 0}}, False),
                  ({'speaker_talking': False, 'swf': {'state': 1, 'allow_progress': 1}}, True)]
        for state, ready in states:
            session.dialogue = lambda instance, state=state: state
            self.assertEqual(session.menu_takes_pick('client'), ready, state)

    def test_dialogue_pick_completion_requires_usable_matching_menus_or_a_complete_close(self):
        option = dict(topic=0x1001, info=0x2001, quest=0, text="News?")
        host = dict(speaker=0x123, menu=False, options=[option], swf=dict(state=-1, allow_progress=-1))
        guest = dict(speaker=0x456, menu=True, options=[option], swf=dict(state=1, allow_progress=1))
        turn = dict(id=8, step=2, target=6, participants=[6])
        for step, info in ((2, 0), (3, 0x2999), (3, option["info"])):
            answer = dict(host, shared=dict(turn, step=step), current_info=info)
            problems = dialogue.guest_line(answer, turn, host["speaker"], 6, {option["info"]})
            self.assertEqual(not problems, step == 3 and info == option["info"])
        cases = [
            ('unchanged usable list can be the next step', {}, {}, True),
            ('hidden old list', {}, {'swf': {'state': 2, 'allow_progress': 1}}, False),
            ('transitioning list', {}, {'swf': {'state': 3, 'allow_progress': 1}}, False),
            ('visible list cannot accept input', {}, {'swf': {'state': 1, 'allow_progress': 0}}, False),
            ('same topic with the wrong INFO', {}, {'options': [{**option, 'info': 0x2999}]}, False),
            ('host menu is not usable', {'menu': True, 'swf': {'state': 2, 'allow_progress': 0}}, {}, False),
            ('host menu still open after releasing its speaker', {'speaker': 0, 'menu': True},
             {'speaker': 0, 'menu': False}, False),
            ('closed menu still holds its speaker', {'speaker': 0}, {'menu': False}, False),
            ('both conversations completely closed', {'speaker': 0}, {'speaker': 0, 'menu': False}, True),
        ]
        for name, host_changes, guest_changes, expected in cases:
            with self.subTest(name=name):
                pair = dict(host=dict(host, **host_changes), guest=dict(guest, **guest_changes))
                self.assertEqual(not dialogue.followed(pair, host["speaker"], guest["speaker"]), expected)

    def runner_fixture(self, action=lambda session: None):
        session = self.session
        files = tempfile.TemporaryDirectory()
        self.addCleanup(files.cleanup)
        session.host.control = Path(files.name)
        session.new_run_dir = lambda kind: Path(tempfile.mkdtemp(dir=files.name))
        session.collect_logs = Mock()
        session.trail_marks = Mock(return_value={})
        session.registry = Registry()
        session.registry.add("first", ["inventory"], action)
        session.registry.add("next", ["inventory"], lambda session: None)
        for name, value in dict(lock_order_reports={}, check_dialogue_trace=[], settle_baseline=[], check_world={},
                                comparison_checks=None, keep_failure=None, replay_refusals_line="").items():
            setattr(session, name, Mock(return_value=value))
        for game in session.games:
            game.read_status = Mock(return_value={"game": game.name or "host", "unverified_callers": 0,
                                                  "copy_waits": {"timeouts": 0}})
        session.observe = Mock()
        return session

    def spawn_horse_session(self):
        session = self.session
        session.say = Mock()
        wolf = {str(0xFF000850): {"identity": {"race": 0x13744}}}
        horse = {str(0xFF000900): {"identity": {"race": 0x131FD}}}
        # An unrelated NPC loads first, then the horse.
        spawned = iter([{"local_actors": {}}, {"local_actors": wolf}, {"local_actors": {**wolf, **horse}}])
        last = {}
        session.local_player = Mock(side_effect=lambda game: last.update(next(spawned, last)) or dict(last))
        def wait_for(description, predicate, *args, **kwargs):
            while not (value := predicate()):
                pass
            return value
        session.wait_for = Mock(side_effect=wait_for)
        session.host_npc_state = Mock(return_value={"session_id": 7})
        session.copy_of = Mock(return_value=0xFF000A00)
        session.player_command = Mock(return_value={"owner": 0xDB1})
        session.faction_rank = Mock(return_value=1)
        session.actor_state = Mock(return_value={"mod": {"fade_state": 0}})
        return session

    def test_spawn_horse_types_the_dev_command_and_names_the_new_horse(self):
        session = self.spawn_horse_session()
        self.assertEqual(session.spawn_horse("client"), "horse")
        session.say.assert_called_once_with("client", "/spawn horse")
        self.assertEqual(session.handles()["horse"], {"host": 0xFF000900, "guest": 0xFF000A00})
        self.assertEqual(session.staged(), [("npc", 0xFF000900)])

    def test_spawn_horse_is_staged_for_cleanup_when_its_copy_never_comes(self):
        session = self.spawn_horse_session()
        session.handles()["horse"] = {"host": 0xFF000123}  # an older horse keeps its name
        session.copy_of = Mock(side_effect=TestFailure("no copy"))
        with self.assertRaises(TestFailure):
            session.spawn_horse("")
        self.assertEqual(session.staged(), [("npc", 0xFF000900)])
        self.assertEqual(session.handles()["horse"], {"host": 0xFF000123})

    def test_registration_is_unique_and_has_a_fixture(self):
        registry = Registry()
        registry.add("ordinary", ["inventory"], lambda session: None)
        registry.add("story", ["late-save"], lambda session: None)
        self.assertEqual(registry["ordinary"].fixture, "baseline")
        self.assertEqual(registry["story"].fixture, "saved-story")
        with self.assertRaisesRegex(ValueError, "duplicate flow"):
            registry.add("ordinary", ["hands"], lambda session: None)

    def test_tags_select_each_canonical_flow_once_and_old_names_are_rejected(self):
        names = self.session.scenario_names([], "hands,inventory")
        self.assertEqual(len(names), len(set(names)))
        self.assertEqual(names.count("player-equipment-guest"), 1)
        self.assertEqual(self.session.scenario_names(["player-equipment-guest"] * 2, None), ["player-equipment-guest"])
        for obsolete in ("equip-host-player", "equip-client-player", "draw-host-player", "draw-client-player",
                         "equip-host-npc", "repair-equipment-drift"):
            with self.assertRaises(TestFailure):
                self.session.scenario_names([obsolete], None)

    def test_fixture_and_account_selection_boundaries_survive(self):
        session = self.session
        default = session.scenario_names([], None)
        for name in default:
            tags = session.registry[name].tags
            self.assertNotIn("late-save", tags)
            if "input" in tags:
                self.assertIn("gate", tags, "other keyboard scenarios require an explicit selection")
        tagged = session.scenario_names([], "session")
        self.assertTrue(all("restart" not in session.registry[n].tags for n in tagged))
        with self.assertRaisesRegex(TestFailure, "unknown tag"):
            session.scenario_names([], "does-not-exist")

    def play_vanilla(self, control="host", built=True):
        session = self.session
        session.command_launch, session.command_duo = Mock(), Mock()
        args = argparse.Namespace(vanilla=True, control=control, attach=False)
        monitors = Mock(stdout="Monitors: 1\n 0: +*DP-1 2560/600x1440/340+0+0  DP-1\n")
        harness = Mock(exists=Mock(return_value=built))
        with patch("coop_harness.commands.VANILLA_HARNESS", harness), \
                patch("coop_harness.commands.subprocess.run", return_value=monitors), \
                patch("coop_harness.commands.subprocess.Popen") as view:
            session.command_play(args)
        return args, view

    def test_play_vanilla_boots_one_game_in_a_window_and_no_view(self):
        args, view = self.play_vanilla()
        self.session.command_launch.assert_called_once_with(args, _game=self.session.host)
        self.session.command_duo.assert_not_called()
        self.assertEqual(self.session.VISIBLE, {""})
        view.assert_not_called()

    def test_play_vanilla_refuses_a_guest_and_a_missing_stand_in(self):
        with self.assertRaisesRegex(TestFailure, "solo"):
            self.play_vanilla(control="guest")
        with self.assertRaisesRegex(TestFailure, "SkyrimCoopVanillaHarness"):
            self.play_vanilla(built=False)
        self.session.command_launch.assert_not_called()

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

    def test_a_rendered_npc_cannot_stand_in_for_the_other_player(self):
        ctx = self.session
        copy = dict(actual=[10, 20, 30], has_3d=True, other_player=True)
        npc = dict(copy, other_player=False)
        ctx.guest.read_status = Mock(return_value={"actors": {"125": copy, "127": npc}})
        for missing in (npc, dict(copy, has_3d=False), dict(copy, actual=None), dict(has_3d=True, actual=[1, 2, 3])):
            ctx.host.read_status = Mock(return_value={"actors": {"126": missing}})
            self.assertIsNone(ctx.both_see_each_other())
        ctx.host.read_status.return_value = {"actors": {"126": copy}}
        self.assertEqual(ctx.both_see_each_other(), {"host": {126: [10, 20, 30]}, "client": {125: [10, 20, 30]}})
        self.assertEqual(ctx.remote_npcs(ctx.actors_on("guest")), {127})

    def test_race_readout_uses_the_requested_games_status(self):
        self.session.host.read_status = Mock(return_value={"world": {"20": {"identity": {"race": 0x13746}}}})
        self.session.guest.read_status = Mock(return_value={"world": {"20": {"identity": {"race": 0x13741}}}})
        self.assertEqual(self.session.race_of("", 20), 0x13746)
        self.assertEqual(self.session.race_of("client", 20), 0x13741)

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
            ctx = Mock(failure=TestFailure)
            with self.subTest(line=line), patch("coop_harness.objects.subprocess.Popen") as spawn:
                process = spawn.return_value
                process.stdout.readline.return_value = line
                if port:
                    with StandInHost(ctx, "full") as bound:
                        self.assertEqual(bound, port)
                        process.terminate.assert_not_called()
                else:
                    with self.assertRaisesRegex(TestFailure, "loopback port"):
                        with StandInHost(ctx, "full"):
                            self.fail("accepted a malformed announcement")
                ctx.run_peer.assert_called_once_with("host", "--refuse", "full")
                spawn.assert_called_once_with(ctx.run_peer.return_value, stdout=subprocess.PIPE, text=True,
                                              start_new_session=True)
                process.terminate.assert_called_once_with()
                process.wait.assert_called_once_with()
                process.stdout.close.assert_called_once_with()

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

    def test_a_pass_with_a_note_is_a_pass(self):
        # PR 109 review: a scene that could not get home passes, the duo booted again after it.
        from coop_harness.runner import passed
        self.assertTrue(passed("PASS"))
        self.assertTrue(passed("PASS [broke the baseline: duo booted again]"))
        self.assertFalse(passed("FAIL (action: nope) [broke the baseline: duo booted again]"))
        self.assertFalse(passed("NOT RUN (--fail-fast)"))

    def test_refusals_are_reported_when_an_action_fails(self):
        session = self.runner_fixture(lambda ctx: (_ for _ in ()).throw(ctx.failure("failed action")))
        session.replay_refusals_line = Mock(return_value="client FF001234 IdleStopInstant x1")
        with patch("coop_harness.runner.log") as output:
            result = session.run_flow("first", {})
        self.assertTrue(result.failures)
        output.assert_any_call("copies refused replayed animations: client FF001234 IdleStopInstant x1")

    def test_a_scene_skyrim_keeps_moving_lists_what_it_did_not_compare_in_the_result(self):
        session = self.runner_fixture()
        session.registry.add("vision", ["quests", "host-moving-bodies"], lambda session: None)
        def compare(known_world, own_checks=False, host_moving=False):
            session.not_compared = ["1019F2", "1019DD"] if host_moving else []
        session.comparison_checks = Mock(side_effect=compare)
        result = session.run_flow("vision", {})
        self.assertFalse(result.failures)
        self.assertEqual(session.comparison_checks.call_args.kwargs["host_moving"], True)
        self.assertIn("2 not compared, still moving on the host: 1019F2, 1019DD", result.notes)
        result = session.run_flow("first", {})
        self.assertEqual(session.comparison_checks.call_args.kwargs["host_moving"], False)
        self.assertEqual(result.notes, [])

    def test_the_result_counts_the_bodies_compared_loosely(self):
        session = self.runner_fixture()
        def compare(known_world, own_checks=False, host_moving=False):
            session.loosened = ["C9FE7 (FLOR 38B0C) unmoved", "C2CE8 (CONT 845) closed chest, other items"]
        session.comparison_checks = Mock(side_effect=compare)
        result = session.run_flow("first", {})
        self.assertFalse(result.failures)
        self.assertIn("2 compared loosely: C9FE7 (FLOR 38B0C) unmoved; C2CE8 (CONT 845) closed chest, other items",
                      result.notes)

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
                        # sudo logs its command line: a secret of the launching shell never rides in it.
                        secrets = {"DASHSCOPE_API_KEY": "sk-1", "CLAUDE_CODE_MESSAGING_TOKEN": "t", "GH_TOKEN": "g",
                                   "ANTHROPIC_BASE_URL": "u", "DB_PASSWORD": "p", "aws_secret_access_key": "a"}
                        with patch.object(session, "ensure_client_netns"), patch.object(session, "user_bus", return_value="bus"):
                            command = session.as_instance_user(["proton"], {**env, **secrets, "STEAM_COMPAT_DATA_PATH": "/p"},
                                                               _game=game)
                        self.assertFalse([part for part in command if part.split("=")[0] in secrets], command)
                        self.assertIn("STEAM_COMPAT_DATA_PATH=/p", command)
        with patch.dict("os.environ", {"WINEDEBUG": "+loaddll"}), patch.object(session, "shown", return_value=True):
            self.assertEqual(session.game_env(_game=session.host)["WINEDEBUG"], "+loaddll")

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

    def test_a_timeout_says_what_was_seen_and_a_crash_stays_as_it_is(self):
        session = self.session
        with patch.object(session, "check_for_crash"), patch.object(session, "observe"):
            with self.assertRaisesRegex(TestFailure, r"Timed out after 0s: surfaces \(head under\)"):
                session.wait_for("surfaces", lambda: False, 0.01, explain=lambda: "head under")
        crash = TestFailure("client crashed: report")
        with patch.object(session, "check_for_crash", side_effect=crash), patch.object(session, "observe"):
            with self.assertRaises(TestFailure) as raised:
                session.wait_for("surfaces", lambda: False, 5, explain=lambda: "head under")
        self.assertIs(raised.exception, crash)

    def test_checkpoints_preserve_original_failure_before_cleanup(self):
        def action(session):
            session.wait_for("wears the sword", lambda: False, 0)
        session = self.runner_fixture(action)
        events = []
        session.keep_failure.side_effect = lambda name, error: events.append(("capture", error))
        session.settle_baseline.side_effect = lambda: events.append(("restore", None)) or []
        result = session.run_flow("first", set())
        phase, error = result.failures[0]
        self.assertEqual(phase, "action")
        self.assertEqual(error.checkpoint, "wears the sword")
        self.assertEqual(set(error.status), {"", "client"})
        self.assertEqual([event for event, _ in events], ["capture", "restore"])
        self.assertTrue(any(call.kwargs.get("description") == "wears the sword" for call in session.observe.call_args_list))

    def test_cleanup_failure_does_not_replace_action_failure(self):
        original = TestFailure("action failed")
        session = self.runner_fixture(Mock(side_effect=original))
        session.settle_baseline.side_effect = RuntimeError("cleanup broke")
        result = session.run_flow("first", set())
        self.assertIs(result.failures[0][1], original)
        self.assertEqual([phase for phase, _ in result.failures], ["action", "cleanup"])
        self.assertFalse(result.restored)

    def test_comparison_failure_is_distinct_and_until_fail_skips_restoration(self):
        session = self.runner_fixture()
        session.comparison_checks.side_effect = TestFailure("copy differs")
        result = session.run_flow("first", set(), until_fail=True)
        self.assertEqual(result.failures[0][0], "comparison")
        session.settle_baseline.assert_not_called()

    def test_saved_story_fixture_rejects_empty_or_qasmoke_homes(self):
        session = self.runner_fixture()
        session.registry.add("story", ["late-save"], lambda session: self.fail("story actions must not run"))
        for home in (None, {"cell_name": "QASmoke", "world": {}}, {"cell_name": None, "world": {}}):
            session.load_home = Mock(return_value=home)
            result = session.run_flow("story", set())
            self.assertEqual(result.failures[0][0], "setup")
            self.assertIn("requires duo --save", str(result.failures[0][1]))

    def test_setup_failure_still_attempts_cleanup(self):
        session = self.runner_fixture()
        session.lock_order_reports.side_effect = RuntimeError("status unavailable")
        result = session.run_flow("first", set())
        self.assertEqual(result.failures[0][0], "setup")
        session.settle_baseline.assert_called_once()

    def batch_fixture(self):
        session = self.runner_fixture()
        session.load_home = Mock(return_value={"world": {}})
        session.upgrade_home = Mock()
        session.trail_marks = Mock(return_value={})
        session.failure_digest = Mock(return_value="original failure")
        session.restart_duo = Mock(return_value={})
        session.checkpoint, session.retry = Mock(), Mock()
        session.save_file = Mock(return_value=Path("/nonexistent/coop-baseline.ess"))
        session.record_flow_history = Mock()
        return session

    def run_batch(self, session, **options):
        args = argparse.Namespace(names=[], tag=None, hold=0, repeat=1, shuffle=False,
                                  seed=None, fail_fast=False, dry_run=False, **options)
        with contextlib.redirect_stdout(io.StringIO()) as output, self.assertRaises(SystemExit):
            session.command_scenario(args)
        return output.getvalue()

    def test_batch_stops_after_unrestorable_world_without_expanding_allowlist(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}]
        output = self.run_batch(session, no_restart=True)
        self.assertIn("NOT RUN (first left the games off the baseline)", output)
        self.assertEqual(session.comparison_checks.call_count, 1)
        session.restart_duo.assert_not_called()

    def test_batch_boots_the_duo_again_after_unrestorable_world_and_goes_on(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}, {}]
        output = self.run_batch(session)
        session.restart_duo.assert_called_once()
        self.assertEqual(session.comparison_checks.call_count, 2)
        self.assertIn("broke the baseline: duo booted again", output)
        self.assertRegex(output, r"next\s+\S+s\s+PASS")
        self.assertIn("baseline broken by           first", output)

    def test_batch_loads_the_baseline_save_instead_of_booting(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}, {}, {}]
        with tempfile.NamedTemporaryFile(suffix=".ess") as save:
            session.save_file.return_value = Path(save.name)
            output = self.run_batch(session)
        session.checkpoint.assert_called_once_with("coop-baseline")
        session.retry.assert_called_once_with("coop-baseline")
        session.restart_duo.assert_not_called()
        self.assertIn("broke the baseline: baseline save loaded", output)
        self.assertRegex(output, r"next\s+\S+s\s+PASS")

    def test_batch_boots_when_the_loaded_save_is_still_dirty(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}, {}]
        settles = iter([[], [], ["host: player wears [1]"]])
        session.settle_baseline.side_effect = lambda **_: next(settles, [])
        with tempfile.NamedTemporaryFile(suffix=".ess") as save:
            session.save_file.return_value = Path(save.name)
            output = self.run_batch(session)
        session.retry.assert_called_once()
        session.restart_duo.assert_called_once()
        self.assertIn("broke the baseline: duo booted again", output)

    def test_batch_boots_when_the_loaded_save_leaves_the_world_different(self):
        session = self.batch_fixture()
        door = {"door": {"lock": "differs"}}
        session.check_world.side_effect = [{}, door, door, {}]
        with tempfile.NamedTemporaryFile(suffix=".ess") as save:
            session.save_file.return_value = Path(save.name)
            output = self.run_batch(session)
        session.retry.assert_called_once()
        session.restart_duo.assert_called_once()
        self.assertIn("broke the baseline: duo booted again", output)

    def test_batch_stops_when_booting_again_fails(self):
        session = self.batch_fixture()
        session.check_world.side_effect = [{}, {"door": {"lock": "differs"}}]
        session.restart_duo.side_effect = TestFailure("the duo did not boot again")
        output = self.run_batch(session)
        self.assertIn("NOT RUN (first left the games off the baseline; restoring the baseline failed: the duo did not boot again)", output)

    def test_batch_off_the_baseline_at_start_boots_the_duo_again(self):
        session = self.batch_fixture()
        session.settle_baseline.side_effect = [["host: not in the baseline cell"], [], []]
        session.comparison_checks.side_effect = TestFailure("fails anyway")
        self.run_batch(session)
        session.restart_duo.assert_called_once()
        self.assertEqual(session.comparison_checks.call_count, 2)

    def test_baseline_names_items_a_flow_left_on_a_player_or_its_copy(self):
        session = self.session
        session.player_copy = Mock(return_value=0xFF000801)
        carried = {0x14: {0xF: 100}, 0xFF000801: {0xF: 100, 0x93B08: 1}}
        session.container_items = Mock(side_effect=lambda game, holder: carried[holder])
        home = {"items": {"player": {"15": 100}, "copy": {"15": 100}}}
        self.assertEqual(session.items_apart("", home), ["host: its copy carries 00093B08 1 (baseline 0)"])
        carried[0xFF000801] = {0xF: 100}
        self.assertEqual(session.items_apart("", home), [])

    def test_reset_closes_a_left_menu_and_restores_the_players_items(self):
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(return_value={}))
        session.game, session.player_snapshot = Mock(return_value=game), Mock(return_value={"equipment": []})
        session.game_state, session.run_console, session.put_player = Mock(return_value={}), Mock(), Mock()
        session.container_items = Mock(return_value={0x12EB7: 2, 0xA: 9})
        session.check_for_crash = Mock()
        # The Journal a flow left open: Esc closes it before anything else.
        session.menus = Mock(side_effect=[{"HUD Menu", "Cursor Menu", "Journal Menu"}] * 2 + [{"HUD Menu"}] * 3)
        session.tap_key = Mock()
        session.apply_session_inis = Mock()
        session.player_record = Mock(return_value={"magic": {"shout": "0:0"}})
        home = {"items": {"player": {str(0x12EB7): 1, str(0xA): 10}}, "equipment": [], "position": [0, 0, 0], "heading": 0}
        session.reset_player("", home)
        session.tap_key.assert_called_once_with("", 0x01)
        commands = [call.args[0] for call in session.run_console.call_args_list]
        self.assertIn("player.removeitem 00012EB7 1", commands)
        self.assertIn("player.additem 0000000A 1", commands)

    def test_a_pose_node_spelled_in_another_case_is_the_same_node(self):
        from coop_harness.comparisons import pose_difference
        node = {"position": [1.0, 2.0, 3.0], "rotate": [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0]}
        self.assertEqual(pose_difference({"Cracks": node}, {"cracks": node}), "")

    def test_restart_boots_with_the_recorded_arguments(self):
        session = self.runner_fixture()
        with tempfile.TemporaryDirectory() as directory:
            session.host.control = Path(directory)
            boot = {"cell": "QASmoke", "save": None, "level": None, "npc": "", "seconds": 30,
                    "boot_timeout": 240, "world_timeout": 180}
            (Path(directory) / "boot.json").write_text(json.dumps(boot))
            session.stop_duo, session.command_duo = Mock(), Mock()
            session.restart_duo()
            session.stop_duo.assert_called_once()
            booted = session.command_duo.call_args.args[0]
            self.assertEqual((booted.cell, booted.keep_running, booted.boot_timeout), ("QASmoke", True, 240))
            (Path(directory) / "boot.json").write_text(json.dumps(dict(boot, load_only=True)))
            with self.assertRaisesRegex(TestFailure, "no baseline"):
                session.restart_duo()
            session.stop_duo.assert_called_once()
            (Path(directory) / "boot.json").unlink()
            with self.assertRaisesRegex(TestFailure, "no boot.json"):
                session.restart_duo()

    def test_a_gait_window_with_nothing_drawn_proves_nothing(self):
        from coop_harness.comparisons import drawn_walks, unwatched_games
        culled = {"1": {"travelled": 0.0, "feet": 0.0, "frames": 0, "hidden_frames": 120}}
        walking = {"2": {"travelled": 160.0, "feet": 150.0, "frames": 120, "hidden_frames": 0}}
        self.assertEqual(drawn_walks(culled), {})
        self.assertEqual(drawn_walks(walking), {2: 160.0})
        self.assertEqual(unwatched_games({}), ["host", "client"])
        self.assertEqual(unwatched_games({"host": 160.0, "client": 0.0}), ["client"])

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

    def test_a_graph_check_turned_off_fails_the_stream_check_at_once(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.failure.side_effect = lambda message: TestFailure(message)
        ctx.graph_stream.side_effect = lambda game, request, timeout=10: ReproActions.graph_stream(ctx, game, request, timeout)
        ctx.game.return_value.rpc.return_value = {"ok": False, "error": "graph comparison disabled by SKYRIMCOOP_GRAPH_CHECK"}
        ctx.game.return_value.name = ""
        with self.assertRaisesRegex(TestFailure, r"\[host\] graph_stream .*disabled by SKYRIMCOOP_GRAPH_CHECK"):
            ReproActions.graph_stream_check(ctx, seconds=0.1)
        ctx.game.return_value.rpc.assert_called_once_with({"cmd": "graph_stream", "take": True}, timeout=10)
        ctx.wait_for.assert_not_called()

    def test_vanilla_ref_steps_turn_the_trace_off_when_the_arrival_fails(self):
        from coop_harness.actions.repro import RefSteps
        with tempfile.TemporaryDirectory() as tmp:
            ctx = Mock()
            ctx.game.return_value.control = Path(tmp)
            ctx.console_on.side_effect = TestFailure("coc failed")
            with self.assertRaises(TestFailure):
                RefSteps.ref_steps(ctx, [0x13489], vanilla=True, arrive="Riverwood")
            self.assertFalse((Path(tmp) / "ref_trace.on").exists())

    def test_vanilla_ref_steps_count_jumps_in_the_traced_window(self):
        from coop_harness.actions.repro import RefSteps
        with tempfile.TemporaryDirectory() as tmp:
            trace = Path(tmp) / "ref_trace.txt"
            # A walk of 1 unit a frame, then one 39-unit position write, then a row past the window and a half line.
            lines = [f"{i * 16000} 13489 {float(i)} 0 0" for i in range(10)] + ["160000 13489 48.0 0 0",
                     "5000000 13489 400.0 0 0", "5016000 13489"]
            ctx = Mock()
            ctx.game.return_value.control = Path(tmp)
            ctx.wait_for.side_effect = lambda what, ready, seconds: trace.write_text("\n".join(lines)) or ready()
            result = RefSteps.ref_steps(ctx, [0x13489], seconds=1.0, vanilla=True)
            self.assertEqual(result["00013489"], {"travelled": 48, "frames": 10, "moving_frames": 10, "jumps": 1,
                                                  "biggest": 39.0})
            self.assertFalse((Path(tmp) / "ref_trace.on").exists())

    def test_sliding_actors_are_those_that_move_without_walking(self):
        from coop_harness.comparisons import sliding_actors
        gait = {"1": {"travelled": 160, "feet": 2}, "2": {"travelled": 160, "feet": 170},
                "3": {"travelled": 550, "feet": 400}, "4": {"travelled": 40, "feet": 0}, "5": {"travelled": 300, "feet": 60}}
        self.assertEqual(sliding_actors(gait), {1: (160, 2), 5: (300, 60)})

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
            session.wait_for = Mock(side_effect=lambda _, predicate, *args, **kw: predicate())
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

        def wait(description, predicate, *args, **kwargs):
            if not (value := predicate()):
                raise session.failure(f"Timed out: {description}")
            return value
        session.wait_for = Mock(side_effect=wait)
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

    def test_discovery_commands_need_no_running_games(self):
        scripts = Path(__file__).resolve().parent
        result = subprocess.run([sys.executable, str(scripts / "coop_test.py"), "scenario", "--dry-run", "--tag", "inventory"],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(result.stdout.strip())


class KeyboardCarry(unittest.TestCase):
    def test_real_press_waits_out_the_guest_arrival_fade(self):
        ctx = Session()
        ready = dict(session=dict(world_ready=True), player_id=2, player=dict(has_3d=True),
                     menus=["HUD Menu"], kill_camera=False)
        guest = ctx.game("guest")
        guest.read_status = Mock(side_effect=[dict(ready, menus=["HUD Menu", "Fader Menu"]), ready])
        ctx.check_for_crash = Mock()
        ctx.hold_key = Mock(side_effect=lambda *_: self.assertEqual(guest.read_status.call_count, 2))
        carry.key(ctx, "guest", "e", 1)
        ctx.hold_key.assert_called_once_with("guest", "e", 1)

    def test_a_sliding_copy_or_stale_measurement_cannot_pass_as_graph_playback(self):
        from coop_harness.checks import Missing, carry as checks
        copy = dict(form=0xFF000808, registration=2, model=4, graph=7)
        gait = dict(registration=2, model=4, graph=7, frames=20, travelled=65, feet=40, first_tick=400, played_tick=840)
        self.assertEqual(checks.walking(dict(copy=copy, gait=gait)), [])
        for field, value in (("registration", 3), ("model", 5), ("graph", 8), ("travelled", 5),
                             ("feet", 10), ("first_tick", 0), ("played_tick", 400), ("frames", 1)):
            with self.subTest(field=field):
                problems = checks.walking(dict(copy=copy, gait={**gait, field: value}))
                self.assertIn("expected walking feet", " ".join(problems))
        for unread in (None, {}, dict(gait, feet=None)):
            with self.subTest(unread=unread), self.assertRaises(Missing):
                checks.walking(dict(copy=copy, gait=unread))

    @staticmethod
    def rows(distance, heading):
        pos = [distance, 0, 0]
        copy = dict(ready=True, player=2, process=True, registration=42, form=0xFF000808, position=pos, root=pos,
                    yaw=heading, looks=True, hands=True, outfit=True, state=True)
        common = dict(present=True, holder=2, body=[distance, 60, 80], carried_base=3, expected_base=3)
        return dict(host=dict(common, held=False, copies=[copy]),
                    guest=dict(common, held=True, position=pos, yaw=heading))

    def test_two_real_positions_and_the_same_actor_are_required(self):
        from coop_harness.checks import Missing, carry as checks
        before, after = self.rows(0, 0), self.rows(42, 0.3)
        self.assertEqual(checks.carrying_problems(after, before, 2), [])
        self.assertEqual(checks.continuity(before["host"], after["host"]), [])
        self.assertEqual(checks.travel(before["host"], after["host"]), [])
        after["host"]["body"] = before["host"]["body"]
        self.assertIn("tankard bodies 42.00 apart", " ".join(checks.carrying_problems(after, before, 2)))
        self.assertIn("tankard travelled 0.00", " ".join(checks.travel(before["host"], after["host"])))
        for field, value, compare, problem in (
            ("registration", 9, checks.continuity, "registration"),
            ("yaw", 0, checks.travel, "copy turned"),
            ("root", [0, 0, 0], checks.travel, "copy travelled"),
        ):
            after = self.rows(42, 0.3)
            after["host"]["copies"][0][field] = value
            with self.subTest(field=field):
                self.assertIn(problem, " ".join(compare(before["host"], after["host"])))
                after["host"]["copies"][0][field] = None
                with self.assertRaises(Missing):
                    compare(before["host"], after["host"])

    def test_a_release_or_second_grab_cannot_pass_as_a_refusal(self):
        from coop_harness.checks import Missing, carry as checks
        before = self.rows(0, 0)
        for player, field, value in (("host", "held", True), ("guest", "held", False),
                                     ("guest", "holder", 1), ("host", "carried_base", 4)):
            after = self.rows(42, 0.3)
            after[player][field] = value
            with self.subTest(player=player, field=field):
                # The same reading ends the live carry at once, before a later poll can hide it.
                for problems in (checks.carrying_problems(after, before, 2),
                                 checks.uninterrupted(after, before, 2, before)):
                    self.assertIn(f"{player} {field}", " ".join(problems))
                after[player][field] = None
                with self.assertRaises(Missing):
                    checks.carrying_problems(after, before, 2)


class NativeArrival(unittest.TestCase):
    def test_waits_for_the_dawnguard_grants_in_the_fresh_inn_fixture(self):
        before = {"perks": [[33590847, 1]], "spells": [94493, 94495]}
        perk = {"perks": before["perks"] + [[0x0200D83A, 1]]}
        spell = {"spells": before["spells"] + [0x02012CCC]}
        self.assertFalse(arrival.initialized(before))
        self.assertFalse(arrival.initialized(before | perk))
        self.assertFalse(arrival.initialized(before | spell))
        self.assertTrue(arrival.initialized(before | perk | spell))

    def test_character_readback_needs_identity_equipment_and_statistics(self):
        record = dict(name="Bryn", level=9, gold=42, worn=2, favorites=1, base_bytes=187, globals=3,
                      base="a", race=54, perks=[[123, 1]], skills="c", spells=[456])
        self.assertTrue(arrival.same_player(record, record | {"base_bytes": 192}))
        for field, value in (("name", "Halla"), ("level", 10), ("gold", 0), ("worn", 1),
                             ("favorites", 0), ("base_bytes", 0), ("globals", 0), ("base", "e"),
                             ("perks", [[123, 2]]), ("skills", "g"), ("spells", [457]), ("race", 33)):
            self.assertFalse(arrival.same_player(record, record | {field: value}))
        self.assertFalse(arrival.same_player({}, {}))


class NpcCopies(unittest.TestCase):
    guest_only = 0xFF000800

    @staticmethod
    def player(number):
        return dict(subject=(1 << 32) | number, form=0xFF000812, handle=72, base=0, mode="copy", registration=7, ready=True,
                    dead=False, model=True, root=[0, 0, 0], position=[0, 0, 0], graph_tick=400, sit=0,
                    state=True, looks=True, outfit=True, hands=True, process=True)

    def rows(self, x=0, tick=100):
        from coop_harness.checks.population import CHICKEN, ORGNAR
        owner = dict(form=ORGNAR, handle=11, base=0x13479, subject=ORGNAR, mode="local", model=True,
                     ready=False, dead=False, position=[x, 0, 0], root=[x, 0, 0], yaw=0, graph_tick=0,
                     registration=0, sit=3)
        # The two games independently chose the same temporary form.
        bird = dict(owner, form=self.guest_only, base=CHICKEN, subject=2**63 + self.guest_only, sit=0)
        hidden = dict(bird, subject=0, mode="hidden", model=False, root=None)
        return [owner, bird, self.player(2)], [
            dict(owner, mode="copy", registration=1, graph_tick=tick, ready=True), hidden,
            dict(bird, form=self.guest_only + 1, handle=42, mode="copy", registration=2, ready=True), self.player(1)]

    def test_guest_native_model_is_gone_and_each_host_actor_has_one_representative(self):
        from coop_harness.checks.population import inn_problems
        host, guest = self.rows()
        self.assertFalse(inn_problems(host, guest))
        for bad in (guest[1:], guest[:2] + guest[3:], guest + [dict(guest[0], form=99, subject=99)],
                    guest + [dict(guest[2], form=100)], guest + [dict(guest[2], base=99, form=100)]):
            self.assertTrue(inn_problems(host, bad))
        for index, change in ((0, dict(form=99)), (0, dict(graph_tick=0)), (0, dict(sit=0)),
                              (0, dict(yaw=1)), (0, dict(root=None)), (0, dict(position=[30, 0, 0])),
                              (1, dict(mode="local")), (1, dict(model=True)), (1, dict(root=[0, 0, 0])), (1, dict(subject=7)),
                              (2, dict(subject=99)), (2, dict(mode="local")), (2, dict(ready=False))):
            with self.subTest(index=index, change=change):
                bad = guest.copy()
                bad[index] = dict(bad[index], **change)
                self.assertTrue(inn_problems(host, bad))

    def test_loaded_innkeeper_requires_matching_host_and_advancing_guest_graph(self):
        from coop_harness.checks.population import innkeeper, playing
        host, guest = self.rows()
        first = innkeeper(host, guest)
        self.assertEqual(first, guest[0])
        self.assertIsNone(innkeeper([], guest))
        self.assertIsNone(innkeeper(*self.rows(tick=0)))
        self.assertFalse(playing(first, first))
        self.assertTrue(playing(first, innkeeper(*self.rows(tick=351)), .25))
        self.assertFalse(playing(first, dict(first, registration=22, graph_tick=501)))

    def test_same_placed_model_moves_to_the_requested_spot_and_keeps_playing(self):
        from coop_harness.checks.population import inn_problems
        first = self.rows()[1][0]
        host, guest = self.rows(96, 6000)
        self.assertFalse(inn_problems(host, guest, first=first, target=96, seconds=5))
        self.assertIn("expected over 10s", " ".join(inn_problems(host, guest, first=first, target=96, seconds=10)))
        self.assertIn("expected within 8 of 96", " ".join(inn_problems(*self.rows(tick=6000), first=first, target=96)))
        for change in (dict(registration=7), dict(subject=9), dict(graph_tick=100),
                       dict(root=first["root"]), dict(position=[60, 0, 0])):
            with self.subTest(change=change):
                self.assertTrue(inn_problems(host, [dict(guest[0], **change), *guest[1:]], first=first, target=96))

    def test_a_rendered_player_can_still_be_unready(self):
        from coop_harness.checks.population import player_problems
        row = self.player(2)
        self.assertFalse(player_problems([row], 2))
        self.assertTrue(player_problems([row], 1))
        for change in (dict(state=False, ready=False, graph_tick=0), dict(ready=False), dict(state=False),
                       dict(root=None), dict(graph_tick=0), dict(registration=0)):
            self.assertTrue(player_problems([dict(row, **change)], 2))

    def test_restoration_needs_the_original_two_references_with_models_and_no_surviving_copy(self):
        from coop_harness.checks.population import restoration
        host, guest = self.rows()
        original, bird = [dict(a, subject=0) for a in host[:2]]
        temporary = {row["form"]: row["handle"] for row in guest[2:]}
        self.assertFalse(restoration([original, bird], original, self.guest_only, temporary))
        for bad in ([original], [original, dict(bird, model=False)], [original, dict(bird, form=99)],
                    [dict(original, registration=2), bird], [guest[0], bird], [original, bird, guest[2]],
                    [original, bird, dict(guest[3], mode="local", subject=0, registration=0)]):
            self.assertTrue(restoration(bad, original, self.guest_only, temporary))

    def test_timeout_names_the_stuck_copy_and_state_difference_without_dumping_the_whole_town(self):
        from coop_harness.checks.population import describe
        _, guest = self.rows(-1213)
        guest[-1].update(state=False, ready=False, graph_tick=0, observed={"level": 1}, expected={"level": 2})
        detail = describe({"guest": dict(actors=guest + [guest[1]] * 2000, changed_models=1, pending_clips=0)})
        self.assertIn("00013486", detail)
        self.assertIn("root_x=-1213", detail)
        self.assertIn("level=1 expected 2", detail)
        self.assertLess(len(detail), 1024)

    def test_quick_leave_needs_a_real_first_copy_and_an_empty_form_table_after_a_second_of_frames(self):
        from coop_harness.checks.population import ORGNAR, retirement
        row = dict(remaining=[], frames=453, left_frame=393, collected_frame=395, first_copy=0xFF000834)
        self.assertFalse(retirement(dict(row, reused=[0xFF000834]), True))
        self.assertTrue(retirement(dict(row, remaining=[dict(handle=123)], reused=[0xFF000834]), True))
        for change in (dict(remaining=[dict(disabled=True, deleted=True)]), dict(frames=452),
                       dict(first_copy=0), dict(first_copy=ORGNAR), dict(left_frame=0), dict(collected_frame=396)):
            self.assertTrue(retirement(dict(row, **change), True))
        self.assertTrue(retirement(dict(row, remaining=[dict(disabled=True, deleted=True)]), False))

    def test_town_pairs_distinct_placed_npcs_even_when_distant_graphs_are_idle(self):
        from coop_harness.checks.population import placed_npcs
        host, guest = self.rows()
        owners = [dict(host[0], form=i, subject=i) for i in range(100, 120)] + host[2:]
        town = [dict(guest[0], form=i, subject=i, registration=i, graph_tick=0) for i in range(100, 120)] + guest[3:]
        self.assertFalse(placed_npcs(owners, town))
        for change in (dict(ready=False), dict(base=0), dict(form=101), dict(subject=101), dict(root=None)):
            with self.subTest(change=change):
                self.assertIn("00000064", " ".join(placed_npcs(owners, [dict(town[0], **change), *town[1:]])))
        self.assertIn("outside the copies", " ".join(placed_npcs(owners, [*town, dict(host[0], form=300, subject=0)])))

    def story(self, **changes):
        """The registered scenario against two fake games. The shared door and walking actions have tests of their own."""
        from coop_harness.actions import inn_visit
        from coop_harness.test_actor_evidence import actor, inn_games, world
        ctx, state = inn_games(self)
        embry, guard = f"_{inn_visit.EMBRY}", f"_{inn_visit.PLAINS_GUARD}"
        npcs = {embry: dict(number=7, name="Embry", leveled=False, sit=3), guard: dict(number=8, name="Guard", level=1000)}
        people = {"host": {form: actor(**npc) for form, npc in npcs.items()},
                  "guest": {form: actor(role="copy", **dict(npc, **changes.get("copies", {}))) for form, npc in npcs.items()}}
        ctx.worlds.side_effect = lambda live: tuple(world(**people[who]) for who in ("host", "guest"))
        released = ctx.actor_on.side_effect
        ctx.actor_on.side_effect = lambda who, form: (people[who][guard] if form == inn_visit.PLAINS_GUARD else released(who, form))
        ctx.actor_state.return_value = dict(mod=dict(fade_state=0))
        ctx.unwatched = Session.unwatched.__get__(ctx)
        state.film.update(changes.get("film", {}))
        ctx.both_go.side_effect = lambda cell, command: state.calls.append(("travel", cell))

        def door(ctx, leader, follower, ref, where):
            state.calls.append((leader, ref))
            state.embry = ({who: rows[embry]["state"]["sit_sleep"] for who, rows in people.items()}
                           if ref == inn_visit.INN_DOOR_INSIDE else {})

        def walks(ctx, cell, walked):
            state.calls.append(("walks", cell))
            walked.update(changes.get("walked", dict(host=200, client=200)))

        flow = Session()
        self.addCleanup(flow.close)
        flow = flow.registry["npc-copies"]
        self.assertEqual((flow.fixture, flow.cell), ("loaded", inn_visit.INN))
        with patch.object(inn_visit, "through_door", door), patch.object(inn_visit, "watch_walks", walks):
            try:
                flow.run(ctx)
            finally:
                self.story_calls = state.calls
        return ctx

    def test_one_visit_covers_the_door_the_town_the_guard_and_both_departures(self):
        ctx = self.story()
        embry = "player.moveto 3550C"
        copies = [("host", [0xFF000020]), ("guest", [0xFF000001, 0xFF000020])]
        self.assertEqual([call for call in self.story_calls if call[1] != "jitter"], [
            ("guest", "player.placeatme 000FA6D9 1"), ("host", "player.placeatme 000FA6D9 1"), ("host", "13486.setpos x 96"),
            ("client", 0x13419), ("client", 0x13424), ("walks", "Riverwood"),
            ("host", embry), ("guest", embry), ("host", "3550C.resetai"), ("host", "1348B.resetai"), ("host", "1348A.resetai"),
            ("travel", "Whiterun plains"), ("host", "D8C56.enable"), ("walks", "RiverwoodSleepingGiantInn"),
            ("guest", "copy_do_nothing"), ("guest", "disconnect"), *copies, ("guest", "leave_on_copy"), ("guest", [])])
        self.assertEqual(ctx.expect_no_copy_races.call_count, 2)
        ctx.expect_props.assert_called_once_with(least=1, seconds=15)
        ctx.start_session.assert_called_once_with("join 10", _game=ctx.guest, until="disconnected")

    def test_a_wrong_copy_stops_the_visit_and_an_unseen_walk_proves_nothing(self):
        for changes, error, reason in (
                (dict(copies=dict(sit=0)), TestFailure, "sit state"),
                (dict(copies=dict(level=1)), TestFailure, "level"),
                (dict(film=dict(place=dict(reversals=55), furniture_reversals=55, furniture_backtrack=40.0)), TestFailure,
                 "stepped back 40.0 units in furniture"),
                (dict(film=dict(place=dict(reversals=50), furniture_reversals=0, most_reversals_60=29,
                                most_backtrack_60=31.0)), TestFailure, "stepped back 31.0 units in 60 frames"),
                (dict(film=dict(furniture=0)), Inconclusive, "no copy moved in furniture"),
                (dict(walked=dict(host=200)), Inconclusive, "client.*no actor walked")):
            with self.subTest(changes=changes), self.assertRaisesRegex(error, reason) as failure:
                self.story(**changes)
            self.assertEqual(failure.exception.verdict, error.verdict)
            self.assertNotIn(("guest", "disconnect"), self.story_calls)


class PlacedPickup(unittest.TestCase):
    fresh = dict(ok=True, known=False, native_present=True, native_item=35, native_quantity=20, held=False,
                 expected=3, carried=3, expected_base=5, carried_base=5)
    gone = dict(ok=True, known=True, present=False, native_present=False, native_item=None, held=False,
                item=35, quantity=20, expected=3, carried=3, expected_base=5, carried_base=5)

    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        controls = tempfile.TemporaryDirectory()
        self.addCleanup(controls.cleanup)
        self.ctx.new_run_dir = Mock(return_value=Path(controls.name))
        self.ctx.trail_marks = self.ctx.failure_digest = Mock()
        self.ctx.collect_logs = self.ctx.record_flow_history = Mock()
        for game in self.ctx.games:
            game.control = Path(controls.name) / (game.name or "host")
            game.control.mkdir()
            game.rpc = Mock(side_effect=AssertionError("unexpected command"))
        self.ctx.hold_duo_for = Mock()
        self.ctx.duo_finish = Mock()
        self.ctx.check_for_crash = Mock()

    @staticmethod
    def status(player_id=0, request=""):
        return dict(lock_status(), ok=True, pid=40 + player_id, player_id=player_id, unverified_callers=0, copy_waits={"timeouts": 0},
                    player=dict(has_3d=True, position=[0, 10, 20], health=90),
                    session=dict(state="ready" if player_id else "idle", request=request, world_ready=True,
                                 port=4141 if player_id else 0),
                    line=dict(online=bool(player_id), sent=260, received=190))

    def scenario(self, *args):
        argv = ["coop_test.py", "scenario", "placed-pickup", "--object", "0000ABCD", "--quantity", "20", *args]
        with patch.object(sys, "argv", argv), patch("coop_harness.game.FRONTS", set()), \
                contextlib.redirect_stdout(io.StringIO()):
            self.ctx.cli()

    def test_copy_display_checks_the_last_frame_on_both_games(self):
        host, guest = self.ctx.games
        for game in self.ctx.games:
            game.rpc = Mock(return_value={"ok": True, "unverified_callers": 0, "copy_waits": {"timeouts": 0}})
        guest.rpc.return_value = {"ok": True, "unverified_callers": 0, "copy_waits": {"timeouts": 1}}
        with self.assertRaisesRegex(TestFailure, "revealed 1"):
            self.ctx.check_copy_waits()
        # The final status of each game; a late reveal also reads both logs (check_copy_waits' load window).
        self.assertEqual(host.rpc.call_args_list[0].args, ({"cmd": "status"},))
        self.assertEqual(guest.rpc.call_args_list[0].args, ({"cmd": "status"},))
        guest.rpc.return_value = {"ok": True}
        with self.assertRaisesRegex(TestFailure, "missing final copy counters"):
            self.ctx.check_copy_waits()
        guest.rpc.return_value = {"ok": True, "unverified_callers": 0, "copy_waits": {"timeouts": 0, "count": 1}}
        self.ctx.check_copy_waits()
        for invalid in (None, False, "0", -1, 1):
            guest.rpc.return_value["unverified_callers"] = invalid
            with self.assertRaisesRegex(TestFailure, "unverified_callers"):
                self.ctx.check_copy_waits()

    def test_a_copy_shown_late_for_its_place_right_after_a_load_is_noted_not_failed(self):
        # death-stage-runs-once (12-18 11:00): three copies "waiting for position" a second after the party load.
        host, guest = self.ctx.games
        def trail(lines):
            return [dict(seq=i, time_ms=t, level="info", text=text) for i, (t, text) in enumerate(lines)]
        loaded = (10_000, "Named 0 of the image's 93 created references in 1.15 ms")
        def replies(timeouts, guest_lines, host_lines=(loaded,)):
            status = {"ok": True, "unverified_callers": 0, "copy_waits": {"timeouts": timeouts}}
            host.rpc = Mock(side_effect=lambda r: dict(ok=True, lines=trail(host_lines)) if r["cmd"] == "log_trail"
                            else dict(status, copy_waits={"timeouts": 0}))
            guest.rpc = Mock(side_effect=lambda r: dict(ok=True, lines=trail(guest_lines)) if r["cmd"] == "log_trail"
                             else status)
        replies(2, [(11_500, "Showing copy FF000DDA after 1 s waiting for position"),
                    (12_000, "Showing copy FF000DDB after 1 s waiting for position")])
        self.ctx.check_copy_waits()
        self.assertEqual(self.ctx.copy_notes,
                         ["client showed 2 copies after a load before their place came: FF000DDA, FF000DDB"])
        # Another reason, or later than 5 s after any load, still fails, and names the copy.
        replies(1, [(11_000, "Showing copy FF000DBD after 1 s waiting for pose")])
        with self.assertRaisesRegex(TestFailure, r"revealed 1 late \(one-second copy deadline\): FF000DBD after pose"):
            self.ctx.check_copy_waits()
        replies(1, [(15_001, "Showing copy 0009E085 after 1 s waiting for position")])
        with self.assertRaisesRegex(TestFailure, "0009E085 after position"):
            self.ctx.check_copy_waits()
        # Only the last `timeouts` reveals are this session's; one the log lost stays late.
        replies(2, [(11_000, "Showing copy FF000DDA after 1 s waiting for position")])
        with self.assertRaisesRegex(TestFailure, "revealed 1 late.*one no longer in the log"):
            self.ctx.check_copy_waits()

    def test_only_the_stopped_hosts_copy_gets_a_half_second_for_its_pose_or_place(self):
        from coop_harness.actions.routes import PartyTrip

        ctx = self.ctx
        ctx.game_stalled = Mock(return_value=contextlib.nullcontext())
        ctx.player_copy = Mock(return_value=0xFF000BAB)
        with patch("coop_harness.actions.routes.time.time_ns", side_effect=[10_000_000_000, 12_000_000_000]):
            with PartyTrip(ctx).host_stalled():
                pass
        ctx.game_stalled.assert_called_once_with("host")
        ctx.player_copy.assert_called_once_with("guest")
        normal = dict(unverified_callers=0, copy_waits=dict(timeouts=0))
        late = dict(normal, copy_waits=dict(timeouts=1))
        for when, form, reason, screen, allowed in (
                (11_000, "FF000BAB", "pose", "client", True),
                (12_400, "FF000BAB", "position", "client", True),
                (12_600, "FF000BAB", "pose", "client", False),
                (9_999, "FF000BAB", "pose", "client", False),
                (11_000, "FF000D00", "pose", "client", False),
                (11_000, "FF000BAB", "pose", "", False),
                (11_000, "FF000BAB", "model", "client", False)):
            with self.subTest(when=when, form=form, reason=reason, screen=screen):
                samples = {"": normal, "client": normal, screen: late}
                line = dict(time_ms=when, text=f"Showing copy {form} after 1 s waiting for {reason}")
                for game in ctx.games:
                    game.rpc = Mock(return_value=dict(ok=True, lines=[line] if game.name == screen else []))
                if allowed:
                    ctx.check_copy_waits(samples)
                    self.assertIn(f"{when - 12_000:+d} ms", ctx.copy_notes[0])
                else:
                    with self.assertRaisesRegex(TestFailure, form):
                        ctx.check_copy_waits(samples)

    def test_an_outdoor_npc_whose_second_ran_out_behind_an_interior_door_is_noted_not_failed(self):
        # party-quick-travel (12-19 19:17): twelve outdoor copies revealed on the first frame inside the inn.
        ctx = self.ctx
        normal = dict(unverified_callers=0, copy_waits=dict(timeouts=0))
        told = "1305 ms after its model, 420 ms when last checked, hidden NPC, outside 9712, the player inside 133C6"

        def check(tails, reason="pose", count=None):
            lines = [dict(time_ms=11_000, text=f"Showing copy FF000D0{i} after 1 s waiting for {reason}{tail}")
                     for i, tail in enumerate(tails)]
            samples = {"": normal, "client": dict(normal, copy_waits=dict(timeouts=count or len(tails)))}
            for game in ctx.games:
                game.rpc = Mock(return_value=dict(ok=True, lines=lines if game.name == "client" else []))
            ctx.check_copy_waits(samples)

        check([f" ({told})"] * 2)
        self.assertEqual(ctx.copy_notes, ["client's player had gone inside before 2 outdoor NPCs could be shown "
                                          "unposed: FF000D00, FF000D01"])
        for name, old, new in (
                ("both outdoors", "player inside 133C6", "player outside 9712"),
                ("both indoors", "outside 9712", "inside 133C6"),
                ("going out", "outside 9712, the player inside 133C6", "inside 133C6, the player outside 9712"),
                ("no cell for the copy", "outside 9712", "nowhere"),
                ("no cell for the player", "inside 133C6", "nowhere"),
                ("a zero cell for the copy", "outside 9712", "outside 0"),
                ("a zero cell for the player", "inside 133C6", "inside 0"),
                ("no previous check told", ", 420 ms when last checked", ""),
                ("a player's copy", "hidden NPC", "hidden player"),
                ("seen before", "hidden NPC", "visible NPC"),
                ("an earlier overdue check", "420 ms when", "1000 ms when"),
                ("no check since its model", "420 ms when", "0 ms when"),
                ("not overdue", "1305 ms after", "999 ms after")):
            with self.subTest(name), self.assertRaisesRegex(TestFailure, "revealed 1 late.*FF000D00 after pose"):
                self.assertIn(old, told)
                check([f" ({told.replace(old, new)})"])
        for reason in ("position", "state", "build"):
            with self.subTest(reason), self.assertRaisesRegex(TestFailure, f"FF000D00 after {reason}"):
                check([f" ({told})"], reason)
        with self.subTest("no details"), self.assertRaisesRegex(TestFailure, "FF000D00 after pose"):
            check([""])
        # A reveal the log lost leaves the whole count unexplained.
        with self.subTest("lost"), self.assertRaisesRegex(TestFailure, "revealed 2 late.*FF000D00.*no longer in the log"):
            check([f" ({told})"], count=2)
        with self.subTest("one real"), self.assertRaisesRegex(TestFailure, "revealed 1 late.*FF000D01 after pose$"):
            check([f" ({told})", f" ({told.replace('player inside', 'player outside')})"])

    def test_a_copy_kept_waiting_by_the_engines_file_line_is_noted_and_our_own_delay_still_fails(self):
        # dialogue-mouse-picks-fine (12-20 04:33): 24 arriving copies, one load started per 45 ms frame.
        ctx = self.ctx
        normal = dict(unverified_callers=0, copy_waits=dict(timeouts=0))
        samples = {"": normal, "client": dict(normal, copy_waits=dict(timeouts=1))}
        told = "(1010 ms after its model, 960 ms when last checked, hidden NPC, inside 133C6, the player inside 133C6)"
        good = dict(copy=0xFF000D00, asked=10_100, finished=11_200, ready=11_250, ahead=14, served=20, updates=24, passed_over=1)

        def check(*waits, reason="pose"):
            line = dict(time_ms=11_010, text=f"Showing copy FF000D00 after 1 s waiting for {reason} {told}")
            for game in ctx.games:
                client = game.name == "client"
                game.rpc = Mock(side_effect=lambda r, client=client: dict(ok=True, waits=list(waits) if client else [])
                                if r["cmd"] == "clip_waits" else dict(ok=True, lines=[line] if client else []))
            ctx.check_copy_waits(samples)

        check(good)
        self.assertEqual(ctx.copy_notes, ["client had 1 late copies ready within a second of their own time, after waiting in "
                                          "Skyrim's file line: FF000D00 1100 ms"])
        self.assertEqual(population.describe_waits([(11_010, "FF000D00", "pose", told)], [good, dict(good, ready=0)]), [
            "FF000D00 shown at 0 waiting for pose, in place -1010: "
            "asked -910, finished +190, ready +240, 14 ahead, 20 served first, 24 updates, passed over 1 | "
            "asked -910, finished +190, not ready, 14 ahead, 20 served first, 24 updates, passed over 1"])
        for name, waits in (
                ("never asked", ()),
                ("another copy's wait", (dict(good, copy=0xFF000D01),)),
                ("asked after it was shown", (dict(good, asked=11_020),)),
                ("files never came", (dict(good, finished=0, ready=0),)),
                ("never ready", (dict(good, ready=0),)),
                ("ready late after its files", (dict(good, ready=12_150),)),
                ("asked late", (dict(good, asked=10_960),)),
                ("asked twice", (dict(good, finished=10_950), dict(good, asked=10_960))),
                ("skipped in the line", (dict(good, passed_over=3),)),
                ("stuck behind a load that never ends", (dict(good, served=1),)),
                ("waited longer than the loads served before it", (dict(good, updates=26),)),
                ("ready before it was in place", (dict(good, asked=9_000, finished=9_900),))):
            with self.subTest(name), self.assertRaisesRegex(TestFailure, "revealed 1 late.*FF000D00 after pose$"):
                check(*waits)
        for reason in ("position", "state", "build"):
            with self.subTest(reason), self.assertRaisesRegex(TestFailure, f"FF000D00 after {reason}"):
                check(good, reason=reason)

    def test_starts_both_sessions_and_activates_once_despite_late_native_results(self):
        host, guest = self.ctx.games
        host_id, guest_id = "a" * 32, "b" * 32
        hosting = self.status(1, host_id)
        joining = self.status(2, guest_id + " join 4141")
        host.rpc.side_effect = [self.status(), self.status(1, "stale"), dict(hosting, player=None), hosting, hosting,
                                self.fresh, self.gone, self.gone, hosting]
        guest.rpc.side_effect = [self.status(), dict(joining, player_id=1), joining, joining,
                                 dict(self.fresh, expected=0, carried=0, expected_base=2, carried_base=2),
                                 {"ok": True}, dict(self.gone, carried=None, carried_base=None),
                                 dict(self.gone, expected=20, carried=20, expected_base=22, carried_base=22), joining]
        with patch("coop_harness.runtime.uuid.uuid4", side_effect=[Mock(hex=host_id), Mock(hex=guest_id)]):
            self.scenario()
        self.assertEqual((host.control / "session.txt").read_text(), host_id + "\n")
        self.assertEqual((guest.control / "session.txt").read_text(), guest_id + " join 4141\n")
        for game in self.ctx.games:
            requests = [call.args[0] for call in game.rpc.call_args_list if call.args[0]["cmd"] != "status"]
            read = {"cmd": "pickup_status", "object": 0xABCD}
            activate = [{"cmd": "activate", "object": 0xABCD}] if game is guest else []
            self.assertEqual(requests, [read, *activate, read, read])

    def test_host_can_take_another_reference_in_a_ready_session(self):
        host, guest = self.ctx.games
        host.rpc.side_effect = [self.status(1), self.status(1), self.fresh, {"ok": True},
                                dict(self.gone, expected_base=25, carried_base=25), self.status(1)]  # ownership changed the key
        guest.rpc.side_effect = [self.status(2), self.status(2), self.fresh, self.gone, self.status(2)]
        self.scenario("--taker", "host")
        self.assertEqual(host.rpc.call_args_list[3].args[0], {"cmd": "activate", "object": 0xABCD})
        self.assertFalse(any((game.control / "session.txt").exists() for game in self.ctx.games))

    def test_both_loaded_games_need_an_actor_and_their_own_session_id_before_connecting(self):
        legacy = self.status()
        del legacy["player_id"]
        for bad in (legacy, dict(legacy, player=0), dict(self.status(), player_id=False),
                    dict(self.status(), player_id=2), dict(self.status(), player=None),
                    dict(self.status(), player=dict(has_3d=False)), dict(self.status(2), player_id=1)):
            with self.subTest(status=bad), self.assertRaises(TestFailure):
                self.ctx.host.rpc.side_effect = [self.status(1)]
                self.ctx.guest.rpc.side_effect = [bad]
                pickup.connect(self.ctx)
        for game in self.ctx.games:
            self.assertFalse((game.control / "session.txt").exists())

    def test_invalid_reference_or_mismatched_sessions_never_activate(self):
        for value in ("0", "FF000001", "100000000"):
            with self.subTest(ref=value), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.scenario("--object", value)
        for game in self.ctx.games:
            game.rpc.assert_not_called()
        other = self.status(2)
        other["session"]["port"] += 1
        self.ctx.host.rpc.side_effect = [self.status(1), self.status(1)]
        self.ctx.guest.rpc.side_effect = [other, other]
        with contextlib.redirect_stderr(io.StringIO()) as output, self.assertRaises(SystemExit):
            self.scenario()
        self.assertIn("port 4141", output.getvalue())

    def test_a_refused_activation_stops_at_the_native_error(self):
        self.ctx.host.rpc.side_effect = [self.status(1), self.status(1), self.fresh]
        self.ctx.guest.rpc.side_effect = [self.status(2), self.status(2), self.fresh,
                                          {"ok": False, "error": "no live reference"}]
        with contextlib.redirect_stderr(io.StringIO()) as output, self.assertRaises(SystemExit):
            self.scenario()
        self.assertIn("no live reference", output.getvalue())

    def test_requires_a_live_baseline_and_proof_on_both_games(self):
        before = dict(host=self.fresh, guest=self.fresh)
        after = dict(host=self.gone, guest=dict(self.gone, expected=23, carried=23, expected_base=25, carried_base=25))
        self.assertTrue(pickup.available(before, 20))
        self.assertTrue(pickup.taken(before, after, "guest", 20))
        for who in before:
            for change in (dict(held=True), dict(native_present=None), dict(native_present=False),
                           dict(native_item=9), dict(native_quantity=19), dict(expected_base=6),
                           dict(carried=None), dict(carried_base=None), dict(known=True, present=False)):
                with self.subTest(who=who, before=change):
                    self.assertFalse(pickup.available({**before, who: {**before[who], **change}}, 20))
            for change in (dict(known=False), dict(present=True), dict(native_present=None), dict(native_present=True),
                           dict(held=True), dict(item=9), dict(quantity=1), dict(expected=None), dict(carried=None),
                           dict(carried_base=None), dict(carried_base=after[who]["carried_base"] + 1)):
                with self.subTest(who=who, after=change):
                    self.assertFalse(pickup.taken(before, {**after, who: {**after[who], **change}}, "guest", 20))
        self.assertFalse(pickup.taken(before, dict(host=self.gone, guest=self.gone), "guest", 20))

    def test_launch_waits_for_the_expected_menu_or_loaded_actor(self):
        ctx = self.ctx
        menu = dict(ok=True, pid=40, player_id=0, menus=["Main Menu"], session=dict(world_ready=False))
        solo = self.status()
        vanilla = dict(pid=40, vanilla=True, game=dict(main_menu=False), session=dict(world_ready=True))

        def wait(label, observe, timeout, launcher, **kwargs):
            sample = observe() or observe()
            self.assertTrue(sample, label)
            return sample

        for at_menu, baseline, loading, ready in (
                (True, False, dict(menu, menus=["Main Menu", "Loading Menu"]), menu),
                (False, False, dict(solo, player=None), solo),
                (False, True, dict(vanilla, session=dict(world_ready=False)), vanilla)):
            args = argparse.Namespace(save="Inn", main_menu=at_menu, vanilla=baseline, boot_timeout=1, world_timeout=1)
            with self.subTest(main_menu=at_menu, vanilla=baseline), patch("coop_harness.runtime.VANILLA_HARNESS"), \
                    patch.multiple(ctx, wait_for=wait, run_console=Mock(), apply_pack_world_memcap=Mock()), \
                    patch.object(ctx.host, "read_status", side_effect=[loading, loading, ready]) as read:
                ctx.await_launch(args, Mock(), _game=ctx.host)
                self.assertEqual(read.call_count, 3)
                self.assertEqual(ctx.run_console.call_count, int(not at_menu))

    def test_creation_and_early_disconnect_do_not_wait_for_a_joined_player(self):
        ctx = self.ctx
        for state, command in (("creating", "create 4141"), ("disconnected", "join 4141")):
            session = dict(request=f"nonce {command}", state=state, world_ready=False)
            ctx.guest.rpc.side_effect = [dict(ok=True, session=session, player_id=0)]
            with patch("coop_harness.runtime.uuid.uuid4", return_value=Mock(hex="nonce")):
                self.assertEqual(ctx.start_session(command, _game=ctx.guest, until=state), session)

    def test_load_only_uses_both_world_heartbeats_without_actor_setup(self):
        ctx = self.ctx
        args = argparse.Namespace(load_only=True, keep_running=True, save="Inn", cell=None, run_dir=ctx.host.control,
                                  boot_timeout=1, world_timeout=1)
        for player, game in enumerate(ctx.games, 1):
            game.rpc.side_effect = None
            game.rpc.return_value = self.status(player)
        ctx.host.install = ctx.host.control
        plugins = ctx.host.install / "Data/SKSE/Plugins"
        (plugins / "SkyrimCoop").mkdir(parents=True)
        (plugins / "SkyrimCoopLoader.dll").write_bytes(b"loader")
        (plugins / "SkyrimCoop/SkyrimCoop.dll").write_bytes(b"deployed")
        ctx.crash_logs = Mock(side_effect=lambda name: [Path("crash-old.log")] if name else [])
        ctx.game_process = Mock(side_effect=lambda name: 52 if name else 39)
        ctx.git_head = Mock(return_value="abcd")
        args.run_dir = ctx.host.control / "run"
        args.run_dir.mkdir()
        with patch.multiple(ctx, check_prerequisites=Mock(), start_launch=Mock(), collect_logs=Mock(),
                            run_console=Mock(), start_session=Mock()), contextlib.redirect_stdout(io.StringIO()):
            ctx.command_duo(args)
            self.assertEqual([call.args[0] for call in ctx.start_launch.call_args_list], [args, args])
            ctx.start_session.assert_not_called()
        boot = json.loads((ctx.host.control / "boot.json").read_text())
        self.assertEqual(boot, json.loads((args.run_dir / "boot.json").read_text()))
        self.assertEqual(boot["revision"], "abcd")
        self.assertEqual(boot["save"], "Inn")
        self.assertTrue(boot["load_only"])
        self.assertEqual(boot["prior_crashes"]["client"], ["crash-old.log"])
        self.assertEqual(boot["processes"], {"": 39, "client": 52})
        self.assertEqual(boot["dll_sha256"]["SkyrimCoop/SkyrimCoop.dll"], hashlib.sha256(b"deployed").hexdigest())
        self.assertEqual(boot["dll_sha256"]["SkyrimCoopLoader.dll"], hashlib.sha256(b"loader").hexdigest())
        table = ctx.status_table()
        self.assertIn("guest: ready port=4141", table)
        self.assertIn("player_id=2", table)
        self.assertIn("host's character", table)
        self.assertRegex(table, r"host's character\s+hp\s+90")
        self.assertNotIn("placed-pickup", ctx.scenario_names([], None))
        self.assertNotIn("placed-pickup", ctx.scenario_names([], "inventory"))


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
        def wait_for(what, check, *_, explain=None):
            if not check():
                raise TestFailure(explain() if explain else what)
        ctx = MagicMock()
        ctx.failure.side_effect = lambda *args: TestFailure(*args)
        ctx.game.return_value.my_games = saves.parent
        ctx.menus.return_value = ["Journal Menu"]
        ctx.menu_var.side_effect, ctx.tap_key.side_effect, ctx.wait_for.side_effect = menu_var, tap, wait_for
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


class RaceTab(unittest.TestCase):
    """clicks_race_tab against a fake race menu whose movie can miss the cursor's move: a press away from its pointer
    only brings the pointer (RaceSexMenu 52387, docs/re/systems/race-menu.md)."""
    def click(self, pointer, takes=True, unread=0, follows=True):
        from coop_harness.actions.join import JoinActions
        from coop_harness.common import BODY_TAB
        menu = {"pointer": pointer, "arrow": "out", "events": [], "clicks": 0, "unread": unread}
        def command(_, request):
            menu["events"].append("down" if request["down"] else "up")
            if request["down"]:
                if menu["pointer"] == BODY_TAB and takes:
                    menu["arrow"] = "down"
                if follows:
                    menu["pointer"] = BODY_TAB
            else:
                menu["clicks"] += menu["arrow"] == "down"
                menu["arrow"] = "over"
        def menu_var(_, __, path):
            if path.endswith("._xmouse") or path.endswith("._ymouse"):
                return menu["pointer"][path.endswith("._ymouse")]
            if menu["unread"]:  # an RPC with no answer
                menu["unread"] -= 1
                return None
            return menu["arrow"]
        def wait_for(what, check, *_, **__):
            for _ in range(5):
                if result := check():
                    return result
            raise TestFailure(what)
        ctx = MagicMock()
        ctx.failure.side_effect = lambda *args: TestFailure(*args)
        ctx.player_command.side_effect, ctx.menu_var.side_effect, ctx.wait_for.side_effect = command, menu_var, wait_for
        ctx.race_pointer.side_effect = lambda: JoinActions.race_pointer(ctx)
        try:
            JoinActions.clicks_race_tab(ctx)
        finally:
            self.events = menu["events"]
        return len(self.events) // 2, menu["clicks"]

    def test_a_pointer_on_the_arrow_takes_one_click(self):
        from coop_harness.common import BODY_TAB
        self.assertEqual(self.click(BODY_TAB), (1, 1))

    def test_a_pointer_elsewhere_takes_a_second_click(self):
        self.assertEqual(self.click((257, 36)), (2, 1))

    def test_an_unread_arrow_state_is_read_again_not_clicked_again(self):
        from coop_harness.common import BODY_TAB
        self.assertEqual(self.click(BODY_TAB, unread=2), (1, 1))

    def test_an_arrow_that_takes_no_press_fails(self):
        with self.assertRaises(TestFailure):
            self.click((257, 36), takes=False)

    def test_a_pointer_that_never_comes_lets_the_button_go(self):
        with self.assertRaises(TestFailure):
            self.click((257, 36), follows=False)
        self.assertEqual(self.events, ["down", "up"])


class PlayFollow(unittest.TestCase):
    """`play`'s follower (coop_harness/follow.py): the steps it takes as the player it follows moves."""

    def steps(self, path, there, heading=0.0, state=None, every=0.25):
        from coop_harness.follow import FollowState, decide
        state = state or FollowState()
        return state, [decide(state, i * every, here, heading, there) for i, here in enumerate(path)]

    def test_sets_the_follow_once_then_leaves_it_to_the_engine(self):
        state, steps = self.steps([[0, 0, 0], [0, 50, 0], [0, 100, 0]], [0, 1000, 0])
        self.assertEqual(steps[0], "follow")
        state.following = True
        _, steps = self.steps([[0, 150, 0], [0, 200, 0]], [0, 1000, 0], state=state)
        self.assertEqual(steps, ["stay", "stay"])

    def test_no_copy_waits(self):
        from coop_harness.follow import FollowState, decide
        state = FollowState()
        self.assertEqual(decide(state, 0.0, [0, 0, 0], 0.0, None), "wait")
        self.assertEqual(state.gone, 0.0)
        self.assertEqual(decide(state, 1.0, [0, 0, 0], 0.0, [0, 100, 0]), "follow")
        self.assertIsNone(state.gone)

    def test_stuck_behind_takes_path_legs_then_is_placed(self):
        from coop_harness.follow import FollowState, STUCK_SECONDS, UNSTICK_TRIES
        stuck = [[0, 0, 0]] * (int(STUCK_SECONDS / 0.25) + 2)
        _, steps = self.steps(stuck, [0, 1000, 0], state=FollowState(following=True, since=-10.0))
        self.assertEqual(steps[-1], "unstick")
        self.assertEqual(self.steps(stuck, [0, 1000, 0], state=FollowState(following=True, since=-10.0,
                                                                           unsticks=UNSTICK_TRIES))[1][-1], "place")

    def test_a_new_follow_gets_its_time_to_set_off(self):
        from coop_harness.follow import SET_OFF_SECONDS, STUCK_SECONDS, FollowState
        standing = [[0, 0, 0]] * (int(SET_OFF_SECONDS / 0.25) - 1)  # seen on the duo: 2-5 s before it moves
        self.assertGreater(SET_OFF_SECONDS, STUCK_SECONDS)
        _, steps = self.steps(standing, [0, 1000, 0], state=FollowState(following=True, since=0.0))
        self.assertNotIn("unstick", steps)

    def test_running_behind_is_not_stuck(self):
        from coop_harness.follow import STUCK_SECONDS, FollowState
        running = [[0, i * 80, 0] for i in range(int(STUCK_SECONDS / 0.25) + 4)]  # 320 units/s
        _, steps = self.steps(running, [0, 1900, 0], state=FollowState(following=True))
        self.assertNotIn("unstick", steps)
        self.assertNotIn("place", steps)

    def test_left_far_behind_is_placed(self):
        from coop_harness.follow import FAR, FollowState
        _, steps = self.steps([[0, 0, 0]], [0, FAR + 1, 0], state=FollowState(following=True))
        self.assertEqual(steps, ["place"])

    def test_closing_in_forgets_the_path_legs(self):
        from coop_harness.follow import FollowState, decide
        state = FollowState(following=True, unsticks=1)
        decide(state, 0.0, [0, 0, 0], 0.0, [0, 100, 0])
        self.assertEqual(state.unsticks, 0)

    def test_standing_faces_the_copy_now_and_then(self):
        import math
        from coop_harness.follow import FACE_EVERY, FollowState
        state = FollowState(following=True)
        standing = [[0, 0, 0]] * 8  # 2 s
        _, steps = self.steps(standing, [100, 0, 0], heading=0.0, state=state)  # faces north, the copy is east
        self.assertIn("face", steps)
        state.faced = 1.75
        _, steps = self.steps([[0, 0, 0]], [100, 0, 0], state=state)  # right after a turn
        self.assertEqual(steps, ["stay"])
        _, steps = self.steps([[0, 0, 0]] * 8, [100, 0, 0], heading=math.pi / 2, state=FollowState(following=True))
        self.assertNotIn("face", steps)  # already facing it
        self.assertGreater(FACE_EVERY, 0)

    def test_walking_does_not_turn(self):
        from coop_harness.follow import FollowState
        walking = [[0, i * 20, 0] for i in range(8)]  # 80 units/s
        _, steps = self.steps(walking, [100, 300, 0], state=FollowState(following=True))
        self.assertNotIn("face", steps)

    def test_another_floor_is_not_arrived(self):
        from coop_harness.follow import STUCK_SECONDS, FollowState
        stuck = [[0, 0, 1000]] * (int(STUCK_SECONDS / 0.25) + 2)  # on a balcony over the copy
        _, steps = self.steps(stuck, [100, 0, 0], state=FollowState(following=True, since=-10.0, unsticks=1))
        self.assertEqual(steps[-1], "unstick")
        self.assertNotIn("face", steps)

    def test_stop_tries_both_cleanups_and_can_try_again(self):
        from coop_harness.follow import Follower
        ctx, calls = Mock(), []
        def command(instance, request):
            calls.append(request["function"])
            if request["function"] == "ClearKeepOffsetFromActor" and calls.count("ClearKeepOffsetFromActor") == 1:
                raise TestFailure("loading")
        ctx.player_command.side_effect = command
        ctx.player_script_call.side_effect = lambda instance, klass, function, args: calls.append(f"{function}{args}")
        follower = Follower(ctx, "client")
        follower.start()
        with self.assertRaises(TestFailure):
            follower.stop()
        self.assertIn("SetPlayerAIDriven[False]", calls)  # given back even though the clear failed
        self.assertTrue(follower.on)
        follower.stop()
        self.assertFalse(follower.on)
        self.assertEqual(calls.count("ClearKeepOffsetFromActor"), 2)

    def test_heading_error(self):
        import math
        from coop_harness.follow import heading_error
        self.assertAlmostEqual(heading_error([0, 0], 0.0, [0, 10]), 0.0)
        self.assertAlmostEqual(heading_error([0, 0], math.pi / 2, [10, 0]), 0.0)
        self.assertAlmostEqual(heading_error([0, 0], 0.0, [0, -10]), 180.0)
        self.assertAlmostEqual(heading_error([0, 0], math.radians(350), [10, 10]), 55.0)


class GoalVerbs(unittest.TestCase):
    def verb_ctx(self, entries=()):
        ctx = MagicMock()
        ctx.failure.side_effect = lambda *args: TestFailure(*args)
        trace = ctx.verb_trace.return_value.__enter__.return_value
        trace.entries, trace.dir = list(entries), Path("/traces/x")
        ctx.verb_trace.return_value.__exit__.return_value = False
        ctx.path_probe.return_value = {}  # no engine to probe
        return ctx

    def test_a_trace_sums_up_speeds_and_where_the_player_stood(self):
        from coop_harness.actions.play_verbs import trace_summary
        pos = lambda t, x: {"kind": "pos", "who": "me", "time": t, "pos": [x, 0, 0]}
        moving = [pos(i * 0.25, i * 100.0) for i in range(5)]
        stopped = [pos(1.0 + i * 0.25, 400.0) for i in range(1, 7)]
        again = [pos(2.5 + i * 0.25, 400.0 + i * 100.0) for i in range(1, 4)]
        graph = [{"kind": "graph", "who": "me", "event": f"e{i}"} for i in range(8)]
        summary = trace_summary(moving + stopped + again + graph)
        self.assertEqual(summary["speed"]["max"], 400)
        self.assertEqual(summary["speed"]["min"], 0)
        self.assertEqual(summary["stalls"], [[1.0, 1.5]])
        self.assertEqual(summary["events"], ["e2", "e3", "e4", "e5", "e6", "e7"])
        self.assertEqual(trace_summary([])["stalls"], [])

    def test_a_walk_that_ran_out_of_time_says_why(self):
        from coop_harness.actions.play_verbs import walk_why
        self.assertEqual(walk_why({"closest": 100, "stalls": 2}, 900), "moved_off")
        self.assertEqual(walk_why({"closest": 100, "stalls": 2}, 150), "stalled")
        self.assertEqual(walk_why({"closest": 100, "stalls": 0}, 150), "timeout")

    def test_a_goal_verb_keeps_its_outcome_and_a_failure_carries_it(self):
        from coop_harness.actions.play_verbs import goal, verb_failure
        ctx = self.verb_ctx()

        @goal
        def fine(ctx, instance, target):
            return {"how": "run"}

        @goal
        def blocked(ctx, instance, target):
            raise verb_failure(ctx, "no_path", "no way", closest=300)

        outcome = fine(ctx, "client", "lydia")
        self.assertEqual((outcome["done"], outcome["how"], outcome["game"], outcome["verb"]), (True, "run", "guest", "fine"))
        self.assertIs(ctx.LAST_VERB, outcome)
        with self.assertRaises(TestFailure) as caught:
            blocked(ctx, "", "lydia")
        report = caught.exception.outcome
        self.assertEqual((report["done"], report["why"], report["closest"], report["failure"]), (False, "no_path", 300, "no way"))
        self.assertIs(ctx.LAST_VERB, report)

    def test_a_refused_path_fails_unless_straight_is_allowed(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.resolve.return_value = 0x837
        ctx.my_position.return_value = [0, 0, 0]
        ctx.place_of.return_value = [500, 0, 0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "refused"
        with self.assertRaises(TestFailure) as caught:
            PlayerVerbs.walk_to(ctx, "client", "lydia", 100.0, straight=False)
        self.assertEqual(caught.exception.outcome["why"], "no_path")
        ctx.steer_to.assert_not_called()
        ctx.player_script_call.assert_called_with("client", "Game", "SetPlayerAIDriven", [False])

    def test_a_menu_blocks_a_verb_by_name(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.takes_input.return_value = False
        ctx.menus.return_value = {"HUD Menu", "Dialogue Menu"}
        with self.assertRaises(TestFailure) as caught:
            PlayerVerbs.can_play(ctx, "")
        self.assertEqual(caught.exception.outcome, {"why": "menu_blocked", "menus": ["Dialogue Menu"]})

    def test_talk_goes_on_with_the_open_conversation(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.talking_to.return_value = True
        ctx.dialogue.return_value = {"options": [{"text": "a"}]}
        ctx.pick.return_value = {"picked": "a", "options": ["b"]}
        outcome = PlayerVerbs.talk(ctx, "", "faendal", ["a"])
        ctx.talk_to.assert_not_called()
        self.assertEqual((outcome["said"], outcome["options"]), (["a"], ["b"]))

    def test_use_fails_when_activating_changes_nothing(self):
        from coop_harness.actions import play_verbs
        ctx = self.verb_ctx()
        ctx.use_state.return_value = {"menus": set(), "sit": 0, "cell": 1, "object": {}}
        with patch.object(play_verbs, "USE_SECONDS", 0.05), self.assertRaises(TestFailure) as caught:
            play_verbs.PlayerVerbs.use(ctx, "", "chest")
        self.assertEqual(caught.exception.outcome["why"], "refused")

    def use_ctx(self, *states):
        ctx = self.verb_ctx()
        ctx.use_state.side_effect = [dict(zip(("menus", "sit", "cell", "object"), state)) for state in states]
        return ctx

    def test_use_on_a_chest_waits_past_its_lid_for_the_menu(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        chest, lid = {"items": {}}, {"items": {}, "lid": 1}
        ctx = self.use_ctx((set(), 0, 1, chest), (set(), 0, 1, lid), (set(), 0, 1, lid), ({"ContainerMenu"}, 0, 1, lid))
        outcome = PlayerVerbs.use(ctx, "", "chest")
        self.assertEqual((outcome["changed"], outcome["menus"]), (["menus", "object"], ["ContainerMenu"]))

    def test_use_on_a_chest_whose_menu_never_opens_is_refused(self):
        from coop_harness.actions import play_verbs
        ctx = self.verb_ctx()
        states = iter([{"menus": set(), "sit": 0, "cell": 1, "object": {"items": {}}}])
        lid = {"menus": set(), "sit": 0, "cell": 1, "object": {"items": {}, "lid": 1}}
        ctx.use_state.side_effect = lambda instance, ref: next(states, lid)
        with patch.object(play_verbs, "USE_SECONDS", 0.05), self.assertRaises(TestFailure) as caught:
            play_verbs.PlayerVerbs.use(ctx, "", "chest")
        self.assertEqual(caught.exception.outcome["why"], "refused")

    def test_use_on_a_door_is_done_when_only_the_door_moved(self):
        from coop_harness.actions import play_verbs
        ctx = self.verb_ctx()
        states = iter([{"menus": set(), "sit": 0, "cell": 1, "object": {"open": 0}}])
        swung = {"menus": set(), "sit": 0, "cell": 1, "object": {"open": 1}}
        ctx.use_state.side_effect = lambda instance, ref: next(states, swung)
        with patch.object(play_verbs, "USE_SECONDS", 0.05):
            self.assertEqual(play_verbs.PlayerVerbs.use(ctx, "", "door")["changed"], ["object"])

    def test_fight_swings_when_a_moving_target_stays_just_out_of_reach(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.resolve.return_value = 0x837
        rows = iter([False, True, True])  # standing; dead after the swing, read by the loop and the check after it
        ctx.actor_row.side_effect = lambda instance, who: {"state": {"dead": who != 0x14 and next(rows)}}
        ctx.reach.side_effect = TestFailure("closest 125 units")
        self.assertEqual(PlayerVerbs.fight(ctx, "client", "wolf")["swings"], 1)
        ctx.attack.assert_called_once()

    def test_clear_fights_who_it_can_walk_to_first_and_skips_who_a_cut_hides(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xB6DBB, 1900), (0xB6DC0, 2400), (0xB6DC1, 2500)]
        ctx.nearby_shared.return_value = [{"host": h, "guest": h + 1, "name": n} for h, n in
                                          ((0xB6DBB, "below"), (0xB6DC0, "far way"), (0xB6DC1, "short way"))]
        off = {"resolved": False}
        probes = {0xB6DBB: {"built": False, "nodes": 2, "start": off, "goal": off, "linked": False, "obstacles": 6},  # behind a cut
                  0xB6DC0: {"built": True, "way_length": 3200},
                  0xB6DC1: {"built": True, "way_length": 2600}}
        ctx.path_probe.side_effect = lambda instance, ref: probes[ref]
        reachable, cut_off = PlayerVerbs.reachable_hostiles(ctx, "", 2600.0)
        self.assertEqual([m["name"] for m in reachable], ["short way", "far way"])
        self.assertEqual([m["name"] for m, _ in cut_off], ["below"])

    def test_a_guest_keeps_a_far_hostile_with_no_copy_yet_to_walk_near_last(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xB6FE4, 3000), (0xB6CE1, 600)]
        ctx.nearby_shared.return_value = [{"host": 0xB6CE1, "guest": 0xB6CE1, "name": "lookout"}]
        ctx.path_probe.return_value = {"built": True, "path_length": 650}
        reachable, cut_off = PlayerVerbs.reachable_hostiles(ctx, "client", 4000.0)
        self.assertEqual([m["name"] for m in reachable], ["lookout", "B6FE4"])
        self.assertNotIn("guest", reachable[1])  # clear walks near, then finds its copy
        self.assertEqual(cut_off, [])

    def test_clear_keeps_a_failure_that_is_not_about_getting_there(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xB6FE4, 1000)]
        ctx.nearby_shared.return_value = [{"host": 0xB6FE4, "guest": 0xB6FE4, "name": "bandit"}]
        ctx.path_probe.side_effect = [{"built": True}, {"built": False, "nodes": 2, "start": {"resolved": False}, "goal": {"resolved": False}}]
        ctx.actor_row.return_value = {"state": {}}
        down = TestFailure("died fighting it")
        down.outcome = {"why": "player_down"}
        ctx.fight.side_effect = down
        ctx.reachable_hostiles.side_effect = lambda *args: PlayerVerbs.reachable_hostiles(ctx, *args)
        with self.assertRaises(TestFailure) as caught:
            PlayerVerbs.clear(ctx, "")
        self.assertIn("died fighting it", str(caught.exception))

    def test_a_guest_does_not_walk_toward_a_spawned_hostile_by_its_host_id(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xFF001234, 3000)]
        ctx.nearby_shared.return_value = []
        reachable, cut_off = PlayerVerbs.reachable_hostiles(ctx, "client", 4000.0)
        self.assertEqual(reachable, [])
        self.assertEqual([line for _, line in cut_off], ["no copy in the guest's game yet"])

    def test_clear_turns_to_the_next_hostile_when_one_walks_behind_a_cut_mid_fight(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        alive = {0xB6FDB, 0xB6FE4}
        ctx.hostiles.side_effect = lambda radius, instance: [(h, 1000) for h in sorted(alive)]
        ctx.nearby_shared.return_value = [{"host": h, "guest": h, "name": f"{h:X}"} for h in (0xB6FDB, 0xB6FE4)]
        cut = set()
        ctx.path_probe.side_effect = lambda instance, ref: {"built": False, "nodes": 2, "start": {"resolved": False}, "goal": {"resolved": False}, "linked": False, "obstacles": 6} if ref in cut else {"built": True, "path_length": ref - 0xB6000}
        ctx.actor_row.return_value = {"state": {}}
        def fight(instance, handle):
            target = ctx.name_handle.call_args[0][1]["host"]
            if target == 0xB6FDB:  # it patrols past the invisible wall as the player comes
                cut.add(target)
                stalled = TestFailure("did not reach it in a straight line")
                stalled.outcome = {"why": "stalled"}
                raise stalled
            alive.discard(target)
        ctx.fight.side_effect = fight
        ctx.reachable_hostiles.side_effect = lambda *args: PlayerVerbs.reachable_hostiles(ctx, *args)
        outcome = PlayerVerbs.clear(ctx, "")
        self.assertEqual(outcome["killed"], ["B6FE4"])
        self.assertEqual(outcome["skipped"], ["B6FDB"])

    def test_fight_stops_when_the_player_falls(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.resolve.return_value = 0x837
        ctx.actor_row.side_effect = lambda instance, who: {"state": {"dead": who == 0x14}}
        with self.assertRaises(TestFailure) as caught:
            PlayerVerbs.fight(ctx, "", "wolf")
        self.assertEqual(caught.exception.outcome["why"], "player_down")
        ctx.attack.assert_not_called()


class McpDuo(unittest.TestCase):
    def test_crash_history_resets_on_a_new_hold_only(self):
        from coop_harness import mcp_tools
        session = MagicMock(REPRO_RECORDING=None)
        session.games = [argparse.Namespace(name=""), argparse.Namespace(name="client")]
        session.crash_logs.side_effect = lambda name: {f"old-{name or 'host'}.log"}
        booting = Mock()
        booting.poll.return_value = None
        with patch.object(mcp_tools, "session", session), patch.object(mcp_tools, "duo", {"process": booting}):
            session.duo_lock.return_value = None  # not held: another run's crashes are not this one's
            mcp_tools.duo_start()
            self.assertEqual(session.KNOWN_CRASHES, {"": {"old-host.log"}, "client": {"old-client.log"}})
            session.KNOWN_CRASHES = {"": set(), "client": set()}  # this run's crash, not yet reported
            session.duo_lock.return_value = argparse.Namespace(role="holder")
            mcp_tools.duo_start()  # asked again during the boot
            self.assertEqual(session.KNOWN_CRASHES, {"": set(), "client": set()})


class Scenes(unittest.TestCase):
    def actor(self, name, session_id, x, role="own", player=False):
        return {"identity": {"name": name}, "mod": {"session_id": session_id}, "role": role, "player": player,
                "placement": {"position": [x, 0, 0]}}

    def test_handles_pair_the_games_by_session_and_number_shared_names(self):
        from coop_harness.actions import repro
        host = {"100": self.actor("Whiterun Guard", 1, 900), "101": self.actor("Whiterun Guard", 2, 100),
                "102": self.actor("Faendal", 3, 500), "103": self.actor("Alone", 4, 10),
                "20": self.actor("Hero", 5, 0, player=True)}
        guest = {"500": self.actor("Whiterun Guard", 1, 900, "copy"), "501": self.actor("Whiterun Guard", 2, 100, "copy"),
                 "102": self.actor("Faendal", 3, 500, "copy"), "20": self.actor("Friend", 6, 0, player=True)}
        named = repro.name_handles(repro.shared_actors(host, guest, [0, 0, 0]))
        self.assertEqual(list(named), ["whiterun_guard", "faendal", "whiterun_guard_2"])
        self.assertEqual((named["whiterun_guard"]["host"], named["whiterun_guard"]["guest"]), (101, 501))

    def test_a_handle_follows_its_copy_and_never_a_reused_id(self):
        from coop_harness.actions.repro import current_copies
        host = {"100": self.actor("Lydia", 7, 0), "20": self.actor("Hero", 1, 0, player=True)}
        wolf_on_the_old_id = {"500": self.actor("Wolf", 9, 0, "copy")}
        handles = {"lydia": {"host": 100, "guest": 500}, "host_player": {"host": 20, "guest": 300}, "chest": {"host": 1, "guest": 2}}
        fresh = current_copies(handles, host, wolf_on_the_old_id)
        self.assertEqual(fresh["lydia"], {"host": 100})  # gone from the guest: not the wolf
        self.assertEqual(fresh["host_player"], handles["host_player"])
        self.assertEqual(fresh["chest"], handles["chest"])
        back = {**wolf_on_the_old_id, "600": self.actor("Lydia", 7, 0, "copy")}
        self.assertEqual(current_copies(handles, host, back)["lydia"], {"host": 100, "guest": 600})

    def test_a_scene_shows_what_differs_at_its_start_and_only_new_differences_fail(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.scene_start.return_value = {"guard level": "Whiterun Guard: level 1000 vs 1"}
        ctx.check_world.return_value = {"318D5": {"collision FishControllerRotation": "a vs b"}}
        ctx.name_nearby.return_value = {}
        started = ReproActions.scene(ctx, at="coc Riverwood")
        self.assertEqual(started["disagree"], ["Whiterun Guard: level 1000 vs 1"])
        self.assertEqual(ctx.SCENE_KNOWN, {"guard level"})
        self.assertEqual(ctx.SCENE_KNOWN_WORLD, {("318D5", "collision FishControllerRotation")})  # the place's own
        ctx.go_far.assert_called_with("", "coc Riverwood")
        ctx.pin_world.assert_called_once()

    def test_known_differences_are_left_out_of_the_lasting_ones(self):
        from coop_harness.observations import Observations
        ctx = Mock()
        ctx.find_desyncs.return_value = [("guard level", "old"), ("lydia hands", "new")]
        self.assertEqual(Observations.lasting_desyncs(ctx, samples=2, interval=0, known={"guard level"}), {"lydia hands": "new"})
        self.assertEqual(Observations.lasting_desyncs(ctx, samples=1, interval=0, known={"guard level", "lydia hands"}), {})

    def test_a_scene_is_remembered_for_a_recording_started_after_it(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.scene_start.return_value = {}
        ctx.check_world.return_value = {}
        ctx.name_nearby.return_value = {"faendal": 300}
        self.assertEqual(ReproActions.scene(ctx, save="Late", at="coc Riverwood")["named"], {"faendal": 300})
        self.assertEqual(ctx.REPRO_PLACE, {"save": "Late", "at": "coc Riverwood", "pin": True})
        ctx.needs_save.assert_called_with("Late")

    def test_unstage_leaves_an_item_a_player_picked_up(self):
        from coop_harness.actions.repro import ReproActions
        staged = [("object", 0xFF000801), ("guest-object", 0xFF000834)]
        ctx = Mock()
        ctx.staged.return_value = staged
        ctx.world_state.side_effect = lambda game, ids: {} if game == "client" else {ids[0]: {}}
        ReproActions.unstage(ctx)
        ctx.console_on.assert_any_call("", "FF000801.disable")
        self.assertNotIn(("client", "FF000834.disable"), [c.args for c in ctx.console_on.call_args_list])
        self.assertEqual(staged, [])

    def test_unstage_takes_back_only_the_staged_surplus(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.staged.return_value = [("item", ("", "12EB7", 1)), ("item", ("client", "A", 1))]
        ctx.staged_item_count.side_effect = lambda game, code: 3 if game == "" else 1  # host: 2 above; guest: spent
        ReproActions.unstage(ctx)
        calls = [c.args for c in ctx.console_on.call_args_list]
        self.assertIn(("", "player.removeitem 12EB7 2"), calls)
        self.assertFalse([c for c in calls if c[0] == "client" and "removeitem" in c[1]])

    def test_pinning_keeps_the_scale_to_put_back(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(REPRO_PIN=None)
        ctx.calendar.return_value = {"scale": 20}
        ctx.game_state.return_value = {"weather": 0x81A}
        ReproActions.pin_world(ctx)
        ctx.console_on.assert_any_call("", "fw 81A")
        ctx.console_on.assert_called_with("", "set timescale to 0")
        ctx.calendar.return_value = {"scale": 0}
        ReproActions.pin_world(ctx)  # pinned twice: the scale before the first
        ReproActions.unpin_world(ctx)
        ctx.console_on.assert_called_with("", "set timescale to 20")
        self.assertIsNone(ctx.REPRO_PIN)

    def spot_ctx(self, floor, sight=None):
        ctx = Mock()
        ctx.failure.side_effect = lambda *args: TestFailure(*args)
        ctx.my_position.return_value = [75000.0, 0.0, 100.0]
        ctx.stage_spot.return_value = [0.0, 0.0, 0.0]
        ctx.player_snapshot.return_value = {"placement": {"rotation": [0, 0, 0.0]}}
        ctx.player_command.side_effect = [{"ray": floor}, {"ray": sight or {"hit": False}}]
        return ctx

    def test_stage_stands_ahead_of_the_host_when_the_party_left_home(self):
        from coop_harness.actions.repro import ReproActions
        ctx = self.spot_ctx({"hit": True, "point": [75000, 250, 90]})
        self.assertEqual(ReproActions.scene_spot(ctx), [75000.0, 250.0, 90])

    def test_stage_refuses_a_spot_with_no_floor_or_out_of_sight(self):
        from coop_harness.actions.repro import ReproActions
        with self.assertRaisesRegex(TestFailure, "no floor"):
            ReproActions.scene_spot(self.spot_ctx({"hit": False}))
        with self.assertRaisesRegex(TestFailure, "between"):
            ReproActions.scene_spot(self.spot_ctx({"hit": True, "point": [0, 0, 0]}, {"hit": True}))

    def test_stage_keeps_the_home_stage_at_home(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.my_position.return_value = [100.0, 0.0, 0.0]
        ctx.stage_spot.return_value = [300.0, 0.0, 0.0]
        self.assertEqual(ReproActions.scene_spot(ctx), [300.0, 0.0, 0.0])
        ctx.player_command.assert_not_called()

    def test_a_story_saves_home_has_its_stage_on_the_hill_not_at_the_hosts_height(self):
        from coop_harness.actions.repro import ReproActions
        ctx = self.spot_ctx({"hit": True, "point": [300, 0, 181]})
        ctx.my_position.return_value, ctx.stage_spot.return_value = [100.0, 0.0, 100.0], [300.0, 0.0, 100.0]
        ctx.load_home.return_value = {"cell_name": None}
        self.assertEqual(ReproActions.scene_spot(ctx), [300.0, 0.0, 181])
        bare = self.spot_ctx({"hit": False})
        bare.my_position.return_value, bare.stage_spot.return_value = [100.0, 0.0, 100.0], [300.0, 0.0, 100.0]
        bare.load_home.return_value = {"cell_name": None}
        with self.assertRaisesRegex(TestFailure, "no floor"):
            ReproActions.scene_spot(bare)

    def test_observe_shows_only_what_changed_after_the_first_look(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(spec=["handles", "read_handle", "refresh_handles"])
        ctx.handles.return_value = {"lydia": {}}
        host = {"placement.position": [0, 0, 0], "ai_state.package": 1, "ai.follow_target": 20, "state.dead": False}
        guest = {"placement.position": [30, 40, 0], "ai_state.package": 2, "ai.follow_target": 0, "state.dead": False}
        ctx.read_handle.return_value = {"host": host, "guest": guest}
        first = ReproActions.watch(ctx, ["lydia"])["lydia"]
        self.assertEqual(first["host"], host)
        self.assertEqual(first["apart"], 50)
        self.assertEqual(first["differs"], {"ai_state.package": [1, 2]})  # a copy's own AI and its place aren't compared
        ctx.read_handle.return_value = {"host": {**host, "state.dead": True}, "guest": guest}
        later = ReproActions.watch(ctx, ["lydia"])["lydia"]
        self.assertEqual((later["host"], later["guest"]), ({"state.dead": [False, True]}, {}))

    def test_observe_names_the_handles_it_knows(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(spec=["handles", "failure", "refresh_handles"])
        ctx.handles.return_value = {"lydia": {}}
        ctx.failure.side_effect = lambda *args: TestFailure(*args)
        with self.assertRaisesRegex(TestFailure, "known: lydia"):
            ReproActions.watch(ctx, ["bandit"])

    def test_a_snapshot_reads_brief_unless_asked_for_all(self):
        from coop_harness.actions.repro import brief
        row = {"identity": {"name": "Lydia"}, "placement": {"position": [1.4, 2.6, 3.0]}, "graph": {"Speed": 1.0}}
        self.assertEqual(brief(row), {"identity.name": "Lydia", "placement.position": [1, 3, 3]})
        self.assertEqual(brief(row, full=True)["graph.Speed"], 1.0)

    def expect_ctx(self):
        from coop_harness.actions.repro import ReproActions
        from coop_harness.runtime import Runtime
        ctx = Mock()
        ctx.failure.side_effect = lambda *args: TestFailure(*args)
        ctx.wait_for = lambda *args, **kw: Runtime.wait_for(ctx, *args, **kw)
        ctx.expect_actor = lambda *args: ReproActions.expect_actor(ctx, *args)  # the real check, through ctx
        ctx.handles.return_value = {}
        ctx.resolve.return_value = 1
        return ctx, ReproActions

    def test_expect_items_compares_what_both_games_hold(self):
        ctx, actions = self.expect_ctx()
        ctx.container_items.side_effect = [{0xF: 5}, {}]
        ctx.item_differences.return_value = "F: 5 (host) vs 0 (guest)"
        with self.assertRaisesRegex(TestFailure, "5 \\(host\\) vs 0"):
            actions.expect(ctx, "chest", "items")
        ctx.item_differences.assert_called_with({0xF: 5}, {}, "host", "guest")

    def test_expect_actor_reads_a_field_of_the_snapshot(self):
        ctx, actions = self.expect_ctx()
        ctx.worlds.return_value = ({"20": {}, "1": {"ai": {"follow_target": 20}}},
                                   {"20": {}, "1": {"ai": {"follow_target": 0}}})
        self.assertEqual(actions.expect(ctx, "lydia", "actor", game="host", field="ai.follow_target", value="set"),
                         {"ai.follow_target": {"host": 20}})
        with self.assertRaisesRegex(TestFailure, "follow_target"):
            actions.expect(ctx, "lydia", "actor", game="guest", field="ai.follow_target", value="set")
        with self.assertRaisesRegex(TestFailure, "the same in both"):
            actions.expect(ctx, "lydia", "actor", field="ai.follow_target")

    def test_expect_stands_judges_only_a_standing_player(self):
        ctx, actions = self.expect_ctx()
        ctx.expect_stands = lambda *args: actions.expect_stands(ctx, *args)
        standing = {"player": True, "state": {}, "placement": {}, "pose": {"floor_gap": 0.0, "pelvis": 71.0, "head": 120.0},
                    "ragdoll": {"bodies": 18, "in_world": 0}}
        lifted = {**standing, "pose": {"floor_gap": 0.0, "pelvis": 2100.0, "head": 2150.0}}
        for row, why in ((standing, None),
                         ({**lifted, "player": False}, "not a player"),
                         ({**lifted, "state": {"sit_sleep": 3}}, "not standing: seated 3"),
                         ({**lifted, "state": {"dead": True}}, "not standing: dead"),
                         ({**standing, "pose": None}, "no pose reading"),
                         (lifted, "skeleton lifted"),
                         ({**standing, "ragdoll": {"bodies": 18, "in_world": 18}}, "18 bodies still in the physics world")):
            ctx.worlds.return_value = ({"20": {}}, {"20": {}, "1": row})
            if why is None:
                self.assertEqual(actions.expect(ctx, "guest_player", "stands", game="guest"), {"stands": ["guest"]})
            else:
                with self.assertRaisesRegex(TestFailure, why):
                    actions.expect(ctx, "guest_player", "stands", game="guest")

    def test_expect_faces_measures_the_heading_against_the_bearing(self):
        import math
        from coop_harness.actions.repro import facing_off
        self.assertAlmostEqual(facing_off([0, 0, 0], math.pi / 2, [100, 0, 0]), 0, places=3)  # facing east, the target east
        self.assertAlmostEqual(facing_off([0, 0, 0], math.pi / 2, [-100, 0, 0]), 180, places=3)  # behind
        self.assertAlmostEqual(facing_off([0, 0, 0], 0.0, [100, 100, 0]), 45, places=3)
        ctx, actions = self.expect_ctx()
        ctx.expect_faces = lambda *args: actions.expect_faces(ctx, *args)
        rows = {1: {"placement": {"position": [0, 0, 0], "rotation": [0, 0, math.pi / 2]}}, 2: {"placement": {"position": [-100, 0, 0]}}}
        ctx.resolve.side_effect = lambda value, game: 1 if value == "lydia" else 2
        world = {"20": {}, "1": rows[1], "2": rows[2]}
        ctx.worlds.return_value = (world, world)
        with self.assertRaisesRegex(TestFailure, "180.0 degrees|180.0}"):
            actions.expect(ctx, "lydia", "faces", within=20, of="guest_player")

    def test_a_held_key_is_spelt_as_xdotool_reads_it(self):
        from unittest.mock import patch
        from coop_harness.actions.input import InputActions
        ctx = Mock()
        ctx.game_window.return_value = ({}, "7")
        with patch("subprocess.run") as run, patch("time.sleep"):
            InputActions.hold_key(ctx, "client", "tab", 0.1)
            InputActions.hold_key(ctx, "client", "r", 0.1)
        sent = [call.args[0][1:] for call in run.call_args_list if call.args[0][1] in ("keydown", "keyup")]
        self.assertEqual(sent, [["keydown", "Tab"], ["keyup", "Tab"], ["keydown", "r"], ["keyup", "r"]])

    def test_expect_actor_takes_a_handle_as_a_target_in_each_game(self):
        ctx, actions = self.expect_ctx()
        ctx.handles.return_value = {"guest_player": {"host": 0xFF000829, "guest": 0x14}}
        rows = {0xFF000829: {"mod": {"session_id": 2}}, 0x14: {"mod": {"session_id": 2}}, 7: {"ai_state": {"head_track": ["session 2"]}}}
        ctx.worlds.side_effect = lambda **kw: tuple({str(k): v for k, v in rows.items()} for _ in range(2))
        ctx.resolve.side_effect = lambda value, game: 7 if value == "lydia" else ctx.handles()[value][game]
        self.assertEqual(actions.expect(ctx, "lydia", "actor", field="ai_state.head_track", value="guest_player"),
                         {"ai_state.head_track": {"host": ["session 2"], "guest": ["session 2"]}})
        rows[7] = {"ai_state": {"head_track": ["session 1"]}}
        with self.assertRaisesRegex(TestFailure, "session 1"):
            actions.expect(ctx, "lydia", "actor", field="ai_state.head_track", value="guest_player")

    def test_expect_agree_is_about_the_handle_unless_all(self):
        ctx, actions = self.expect_ctx()
        ctx.handles.return_value = {"lydia": {"host": 0xA2C8E}}
        ctx.check_desync.return_value = ["Lydia [host 000A2C8E, sid 3]: health", "Wolf [host 00000999, sid 4]: pose"]
        ctx.check_world.return_value = {}
        with self.assertRaisesRegex(TestFailure, "Lydia"):
            actions.expect(ctx, "lydia", "agree")
        ctx.handles.return_value = {"bandit": {"host": 0x111}}
        self.assertEqual(actions.expect(ctx, "bandit", "agree"), {"agree": True})
        with self.assertRaisesRegex(TestFailure, "Wolf"):
            actions.expect(ctx, "all", "agree")

    def test_expect_agree_runs_the_world_check_on_the_handle(self):
        ctx, actions = self.expect_ctx()
        ctx.check_desync.return_value = []
        ctx.check_world.return_value = {"C2CE8 (CONT C2CDD)": {"pose": "DoorLeft turned differently"},
                                        "111 (DOOR 222)": {"open_state": "1 vs 3"}}
        ctx.handles.return_value = {"chest": {"host": 0xC2CE8, "guest": 0xC2CE8}}
        with self.assertRaisesRegex(TestFailure, "DoorLeft"):
            actions.expect(ctx, "chest", "agree")
        ctx.handles.return_value = {"barrel": {"host": 0xC2CE, "guest": 0xC2CE}}
        self.assertEqual(actions.expect(ctx, "barrel", "agree"), {"agree": True})
        ctx.check_world.return_value = {"created CONT C2CDD at (1, 2, 3) (FF000842 on host)": {"pose": "DoorLeft turned differently"}}
        ctx.handles.return_value = {"placed": {"host": 0xFF000842, "guest": 0xFF000901}}
        with self.assertRaisesRegex(TestFailure, "DoorLeft"):
            actions.expect(ctx, "placed", "agree")

    def test_expect_actor_waits_up_to_its_seconds(self):
        ctx, actions = self.expect_ctx()
        readings = iter([0, 0, 20])
        ctx.worlds.side_effect = lambda **kw: ({"20": {}}, {"20": {}, "1": {"ai": {"follow_target": next(readings)}}})
        self.assertEqual(actions.expect(ctx, "lydia", "actor", game="guest", field="ai.follow_target", value="set", seconds=5),
                         {"ai.follow_target": {"guest": 20}})

    def test_an_expected_false_or_zero_survives_the_export(self):
        from coop_harness.actions import repro
        for value in (False, 0):
            entries = [{"tool": "expect", "ok": False,
                        "args": {"name": "wolf", "check": "actor", "game": "host", "field": "state.dead", "value": value}}]
            namespace = {}
            exec(compile(repro.export_scenario(entries, "x", "doc", []), "recorded", "exec"), namespace)
            ctx = Mock()
            namespace["run"](ctx)
            self.assertIs(ctx.expect.call_args.kwargs["value"], value)

    def test_a_reset_forgets_the_scene_for_the_next_recording(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(REPRO_PLACE={"at": "coc Riverwood"}, SCENE_KNOWN={"guard level"}, REPRO_SEEN={"lydia": {}})
        ReproActions.forget_scene(ctx)
        self.assertEqual((ctx.REPRO_PLACE, ctx.SCENE_KNOWN, ctx.REPRO_SEEN), (None, set(), {}))

    def test_a_goal_recording_exports_with_its_scene(self):
        from coop_harness.actions import repro
        entries = [{"tool": "scene", "args": {"save": "Late", "at": "coc Riverwood", "pin": True}, "ok": True},
                   {"tool": "stage", "args": {"spec": {"npcs": [{"name": "wolf", "base": "23ABE"}]}}, "ok": True},
                   {"tool": "go_to", "args": {"game": "host", "target": "wolf"}, "ok": True},
                   {"tool": "fight", "args": {"game": "host", "target": "wolf"}, "ok": False},
                   {"tool": "expect", "args": {"name": "all", "check": "agree"}, "ok": False}]
        code = repro.export_scenario(entries, "scene-repro", "doc", ["recorded"])
        namespace = {}
        exec(compile(code, "recorded", "exec"), namespace)
        self.assertIn("scene", namespace["TAGS"])
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls], ["scene", "stage", "go_to", "expect", "unstage"])
        ctx.scene.assert_called_with(save="Late", at="coc Riverwood", pin=True)

    def test_a_scene_flow_is_run_only_by_name_and_alone(self):
        session = Session()
        self.addCleanup(session.close)
        session.registry.add("place", ["scene"], lambda session: None)
        self.assertEqual(session.registry["place"].fixture, "scene")
        self.assertNotIn("place", session.scenario_names([], None))
        self.assertEqual(session.scenario_names(["place"], None), ["place"])
        self.assertEqual(session.registry["faendal-letter"].fixture, "scene")


class Repro(unittest.TestCase):
    def test_props_compare_each_copy_with_its_owner(self):
        from coop_harness.actions.repro import props_differences
        def row(role, sid, props, has_3d=True, name="Hilde"):
            return {"role": role, "mod": {"session_id": sid}, "identity": {"name": name},
                    "placement": {"has_3d": has_3d}, "state": {"anim_objects": props}}
        host = {"world": {"218420": row("own", 30, [[468903, True]]), "1": row("own", 31, [], name="Hod"),
                          "2": row("own", 32, [[409857, False]], name="Embry")}}
        guest = {"world": {"9": row("copy", 30, []), "8": row("copy", 31, []),
                           "7": row("copy", 32, [], has_3d=False)}}
        apart, compared = props_differences(host, guest)
        self.assertEqual(apart, {"Hilde 00035534": ([(468903, True)], [])})  # Embry's copy has no 3D: not compared
        self.assertEqual(compared, 1)
        guest["world"]["9"]["state"]["anim_objects"] = [[468903, True]]
        self.assertEqual(props_differences(host, guest), ({}, 1))

    def test_a_recording_exports_as_a_scenario_keeping_its_failing_expect(self):
        from coop_harness.actions import repro
        entries = [
            {"tool": "duo_start", "args": {}, "ok": True},
            {"tool": "stage", "args": {"spec": {"objects": [{"name": "sword", "base": "12EB7"}]}}, "ok": True},
            {"tool": "world_freeze", "args": {"frozen": True}, "ok": True},
            {"tool": "press", "args": {"game": "guest", "key": "r", "seconds": 0.2}, "ok": True},
            {"tool": "console", "args": {"game": "host", "line": "bad"}, "ok": False},
            {"tool": "observe", "args": {"names": ["sword"]}, "ok": True},
            {"tool": "expect", "args": {"name": "sword", "check": "same_place", "within": 5.0}, "ok": False},
        ]
        code = repro.export_scenario(entries, "guest-drop-repro", "The guest's dropped sword.", ["recorded"])
        namespace = {}
        exec(compile(code, "recorded", "exec"), namespace)
        self.assertEqual(namespace["NAME"], "guest-drop-repro")
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls],
                         ["stage", "freeze_world", "hold_key", "expect", "unstage"])
        ctx.hold_key.assert_called_with("client", "r", 0.2)

    def test_player_verbs_record_as_their_session_calls(self):
        from coop_harness.actions import repro
        entries = [{"tool": "go_to", "args": {"game": "guest", "target": "lydia", "within": 120.0}, "ok": True},
                   {"tool": "talk", "args": {"game": "guest", "target": "lydia", "say": ["follow me", "2"]}, "ok": True},
                   {"tool": "leave_dialogue", "args": {}, "ok": True},
                   {"tool": "menu", "args": {"game": "host", "name": "InventoryMenu", "show": True}, "ok": True}]
        namespace = {}
        exec(compile(repro.export_scenario(entries, "talk-repro", "doc", []), "recorded", "exec"), namespace)
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls], ["go_to", "talk", "close_dialogues", "menu", "unstage"])
        ctx.go_to.assert_called_with("client", "lydia", 120.0, False, False)
        ctx.talk.assert_called_with("client", "lydia", ["follow me", 2])

    def test_walk_to_runs_straight_when_the_engine_finds_no_path(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x837
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [650.0, 0.0, 0.0]
        ctx.is_actor.return_value = True
        ctx.follow_run.return_value = "stalled"
        ctx.path_leg.return_value = "refused"
        ctx.path_probe.return_value = {}
        outcome = PlayerVerbs.walk_to(ctx, "client", "lydia", 150.0)
        self.assertFalse(outcome["pathed"])
        self.assertEqual(outcome["probe"], "no path probe")  # the engine's view goes with the straight run
        ctx.steer_to.assert_called_with("client", "lydia", 150.0)
        ctx.player_script_call.assert_called_with("client", "Game", "SetPlayerAIDriven", [False])

    def test_a_recording_started_after_staging_starts_from_the_scene(self):
        from coop_harness.actions import repro
        session = Session()
        self.addCleanup(session.close)
        session.REPRO_SCENE = [{"npcs": [{"name": "lydia", "base": "0xA2C8E"}]}]
        session.booted_save = Mock(return_value=None)
        with tempfile.TemporaryDirectory() as folder, patch.object(repro, "RECORDINGS", Path(folder)):
            path = Path(session.record_start("walk"))
            session.record_call("walk_to", {"game": "guest", "target": "lydia"}, True)
            entries = [json.loads(line) for line in path.read_text().splitlines()]
        self.assertEqual([e["tool"] for e in entries], ["stage", "walk_to"])
        self.assertEqual(entries[0]["args"]["spec"]["npcs"][0]["name"], "lydia")

    def test_pick_waits_for_the_response(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        menus = iter([{"open": True, "current_info": 0, "options": [{"text": "a"}, {"text": "b"}]},
                      {"open": True, "current_info": 7, "options": [{"text": "a"}, {"text": "b"}]},
                      {"open": True, "current_info": 0, "options": [{"text": "a"}, {"text": "b"}]}])
        ctx.dialogue.side_effect = lambda instance: next(menus)
        ctx.menus.return_value = {"Dialogue Menu"}
        ctx.player_command.return_value = {"ok": True}
        def wait_for(what, check, seconds):
            while not (result := check()):
                pass
            return result
        ctx.wait_for.side_effect = wait_for
        self.assertEqual(PlayerVerbs.pick(ctx, "", "b"), {"picked": "b", "options": ["a", "b"]})
        ctx.pick_line_with_keys.assert_called_with("", 1)  # real input, as a player

    def test_a_pick_that_opens_barter_is_answered(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.dialogue.return_value = {"open": True, "current_info": 0, "options": [{"text": "What have you got for sale?"}]}
        ctx.menus.return_value = {"Dialogue Menu", "BarterMenu"}
        ctx.wait_for.side_effect = lambda what, check, seconds: check()
        self.assertEqual(PlayerVerbs.pick(ctx, "", "sale"), {"picked": "What have you got for sale?", "menu": "BarterMenu"})

    def test_a_late_save_flow_exports_with_its_save_and_without_reads(self):
        from coop_harness.actions import repro
        entries = [{"tool": "needs_save", "args": {"save": "LateX"}, "ok": True},
                   {"tool": "travel", "args": {"game": "host", "command": "coc Riverwood"}, "ok": True},
                   {"tool": "console", "args": {"game": "host", "line": "getstage FreeformRiverwood01"}, "ok": True},
                   {"tool": "harness", "args": {"game": "host", "request": {"cmd": "dialogue"}}, "ok": True},
                   {"tool": "talk", "args": {"game": "host", "target": "faendal", "say": ["0"]}, "ok": True},
                   {"tool": "expect", "args": {"name": "FreeformRiverwood01", "check": "stage", "value": [10]}, "ok": True}]
        namespace = {}
        exec(compile(repro.export_scenario(entries, "letter", "doc", []), "recorded", "exec"), namespace)
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls], ["needs_save", "go_far", "talk", "expect", "unstage"])
        ctx.talk.assert_called_with("", "faendal", [0])
        self.assertIn("late-save", namespace["TAGS"])
        ctx.expect.assert_called_with("FreeformRiverwood01", "stage", value=[10])

    def test_walk_to_walks_round_what_stops_a_run(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.path_probe.return_value = {}
        ctx.resolve.return_value = 0x1348C
        places = iter([[0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [600.0, 0.0, 0.0], [990.0, 0.0, 0.0], [990.0, 0.0, 0.0]])
        ctx.my_position.side_effect = lambda instance: next(places)
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = True
        ctx.follow_run.side_effect = ["stalled", "arrived"]
        ctx.path_leg.return_value = "done"
        outcome = PlayerVerbs.walk_to(ctx, "", "faendal", 150.0)
        self.assertEqual((outcome["pathed"], outcome["runs"], outcome["legs"]), (True, 2, 1))
        ctx.steer_to.assert_not_called()

    def test_walk_to_paths_to_an_object(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.path_probe.return_value = {}
        ctx.resolve.return_value = 0x5000
        places = iter([[0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [950.0, 0.0, 0.0], [950.0, 0.0, 0.0]])
        ctx.my_position.side_effect = lambda instance: next(places)
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "arrived"
        self.assertEqual(PlayerVerbs.walk_to(ctx, "", "door", 100.0)["legs"], 1)
        ctx.follow_run.assert_not_called()

    def test_talk_follows_an_npc_that_walked_out_of_reach_before_the_press(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x1348C
        ctx.my_position.return_value = [0.0, 0.0, -60.0]  # a bank below him: 3D reach
        ctx.place_of.side_effect = lambda *a: (  # in reach at the press, walked on after it, caught up
            [80.0, 0.0, 0.0] if ctx.walk_to.called else [176.0, 0.0, 0.0] if ctx.activate_ref.called else [120.0, 0.0, 0.0])
        ctx.talking_to.side_effect = lambda *a: ctx.activate_ref.call_count >= 2
        ctx.wait_for.side_effect = lambda what, predicate, seconds: predicate() or (_ for _ in ()).throw(TestFailure(what))
        ctx.dialogue.return_value = {"options": [{"text": "What's your problem with Sven?"}]}
        PlayerVerbs.talk_to(ctx, "", "faendal")
        self.assertEqual(ctx.activate_ref.call_count, 2)  # pressed, found him walked off, closer, pressed again
        ctx.walk_to.assert_called_once_with("", "faendal", 80.0)

    def test_walk_to_a_target_already_in_reach_moves_nobody(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x5000
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [10.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_probe.return_value = {"crossing": {"route": [[0, 0, 0]], "to": [300, 0, 0], "gap": 300.0}}
        self.assertEqual(PlayerVerbs.walk_to(ctx, "", "door", 100.0)["crossings"], 0)
        ctx.cross.assert_not_called()
        ctx.path_leg.assert_not_called()

    def test_walk_to_crosses_a_cut_navmesh_by_input_then_paths_on(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x5000
        ctx.my_position.side_effect = lambda instance: (
            [950.0, 0.0, 0.0] if ctx.path_leg.called else [600.0, 0.0, 0.0] if ctx.cross.called else [0.0, 0.0, 0.0])
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "arrived"
        crossing = {"route": [[0, 0, 0]], "to": [300, 0, 0], "gap": 300.0}
        ctx.path_probe.side_effect = lambda *args: {} if ctx.cross.called else {"crossing": crossing}
        walked = PlayerVerbs.walk_to(ctx, "", "door", 100.0, straight=False)
        self.assertEqual((walked["pathed"], walked["crossings"]), (True, 1))
        ctx.path_leg.assert_called()  # on by path once across
        ctx.cross.assert_called_once_with("", crossing)

    def test_a_path_the_engine_ends_at_once_is_refused(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [650.0, 0.0, 0.0]
        ctx.player_command.side_effect = lambda instance, request: (
            {"ok": True, "id": 5} if request["cmd"] == "papyrus_call" else {"ok": True, "done": True, "value": False})
        self.assertEqual(PlayerVerbs.path_leg(ctx, "", 0x837, 150.0, time.monotonic() + 10), "refused")

    def test_a_walk_fails_in_seconds_not_minutes(self):
        from coop_harness.actions.play_verbs import travel_seconds, RUN_SPEED
        self.assertAlmostEqual(travel_seconds(2500, 250), 30.0)
        self.assertLess(travel_seconds(1000), 20.0)  # running: 1000 units take ~3 s
        self.assertEqual(travel_seconds(0), 10.0)
        self.assertGreater(RUN_SPEED, 300)

    def test_a_run_that_stops_moving_has_stalled(self):
        from coop_harness.actions.play_verbs import stalled
        moving = [(t / 10, [35.0 * t, 0.0, 0.0]) for t in range(30)]
        self.assertFalse(stalled(moving, 2.9))
        stuck = moving[:10] + [(t / 10, [315.0 + t * 0.5, 0.0, 0.0]) for t in range(10, 30)]
        self.assertTrue(stalled(stuck, 2.9))
        self.assertFalse(stalled(stuck[:5], 0.4))  # not under way long enough to tell

    def clock(self, module):
        """A controlled clock in that module's `time`: time.sleep moves it on."""
        now = [0.0]
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch.object(module.time, "monotonic", lambda: now[0]))
        stack.enter_context(patch.object(module.time, "sleep", lambda seconds: now.__setitem__(0, now[0] + seconds)))
        return now

    def test_a_run_by_input_waits_out_its_ready_conditions(self):
        from coop_harness.actions import play_verbs as verbs
        now = self.clock(verbs)
        ctx = Mock()
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.act_start.return_value = 1
        ctx.player_command.side_effect = lambda instance, request: {"id": 1, "phase": "ready" if now[0] < 3 else "ended",
                                                                    "outcome": {"status": "done"}}
        self.assertTrue(verbs.PlayerVerbs.run_straight(ctx, "", 0x837, 100.0))

    def test_a_long_walk_to_an_object_gets_a_walk_s_time(self):
        from coop_harness.actions import play_verbs as verbs
        now = self.clock(verbs)
        ctx = Mock()
        ctx.path_probe.return_value = {}
        ctx.resolve.return_value = 0x837
        ctx.is_actor.return_value = False
        ctx.my_position.side_effect = lambda instance: [now[0] * 80.0, 0.0, 0.0]
        ctx.place_of.return_value = [10000.0, 0.0, 0.0]
        def leg(*args):
            now[0] += 4.0
            return "done"
        ctx.path_leg.side_effect = leg
        self.assertTrue(verbs.PlayerVerbs.walk_to(ctx, "", "door", 100.0)["pathed"])

    def test_a_walk_round_a_river_gets_the_engine_path_s_time(self):
        from coop_harness.actions import play_verbs as verbs
        now = self.clock(verbs)
        ctx = Mock()
        ctx.resolve.return_value = 0x1341F
        ctx.is_actor.return_value = False
        ctx.path_probe.return_value = {"built": True, "path_length": 6000}  # 1000 straight, 6000 by the bridge
        ctx.my_position.side_effect = lambda instance: [min(1000.0, max(0.0, now[0] - 60.0) * 80.0), 0.0, 0.0]
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        def leg(*args):
            now[0] += 4.0
            return "done"
        ctx.path_leg.side_effect = leg
        self.assertTrue(verbs.PlayerVerbs.walk_to(ctx, "", "door", 100.0)["pathed"])  # 72 s along: within 6000's time

    def test_a_run_gets_its_time_to_set_off_before_standing_still_counts(self):
        from coop_harness.actions.play_verbs import set_off
        self.assertFalse(set_off([0, 0, 0], [0, 0, 0], 2.0))  # the engine has not started it yet
        self.assertTrue(set_off([0, 0, 0], [50, 0, 0], 2.0))
        self.assertTrue(set_off([0, 0, 0], [0, 0, 0], 6.0))

    def test_always_run_is_switched_on_for_a_walk_and_back_after(self):
        from coop_harness.actions.play_verbs import always_running
        ctx = Mock()
        states = iter([{"always_run": False}, {"always_run": True}])
        ctx.local_player.side_effect = lambda instance: next(states)
        ctx.wait_for.side_effect = lambda what, check, seconds: check()
        with always_running(ctx, "client"):
            self.assertEqual(ctx.toggle_always_run.call_count, 1)
        self.assertEqual(ctx.toggle_always_run.call_count, 2)
        ctx.reset_mock()
        ctx.local_player.side_effect = None
        ctx.local_player.return_value = {"always_run": True}
        with always_running(ctx, ""):
            pass
        ctx.toggle_always_run.assert_not_called()

    def test_handles_resolve_per_game(self):
        session = Session()
        self.addCleanup(session.close)
        session.name_handle("lydia", {"host": 0x812, "guest": 0x833})
        self.assertEqual(session.resolve("lydia", "host"), 0x812)
        self.assertEqual(session.resolve("lydia", "client"), 0x833)
        self.assertEqual(session.resolve("player", "guest"), 0x14)
        with self.assertRaises(TestFailure):
            session.resolve("nobody", "host")


CONTENDER = """
import sys
sys.path.insert(0, sys.argv[1])
from coop_harness.duo_lock import DuoLock
home, worktree, name, stops = sys.argv[2:6]
def stop(command, holder_worktree):
    open(stops, "a").write(holder_worktree + "\\n")
    return True
lock = DuoLock(home, worktree, name, stop=stop)
print("role", lock.acquire(name, timeout=60), flush=True)
sys.stdin.readline()
lock.release("done")
print("released", flush=True)
"""


class Terrain(unittest.TestCase):
    """coop_harness/terrain.py: walking from the player's cell over a scan's columns, and the views."""

    def scan(self, floors, player=(0, 0), toward=None, low=()):
        """A scan of one row per string: a digit is a floor that many tens of units up, '#' a block 500 up, ' ' nothing
        hit; 50-unit cells, the west edge at 0. `low`: cells with 60 units of headroom."""
        rows, cols = len(floors), len(floors[0])
        columns = []
        for r, line in enumerate(floors):
            for c, mark in enumerate(line):
                if mark == " ":
                    columns.append([])
                elif mark == "#":
                    columns.append([[500, 1.0, 0, 30, -1, False]])
                else:
                    headroom = 60 if (r, c) in low else -1
                    columns.append([[int(mark) * 10, 1.0, 0, 30, headroom, False]])
        def at(cell, z):
            return [cell[1] * 50 + 25, (rows - cell[0]) * 50 - 25, z]
        return {"cell": 50.0, "rows": rows, "cols": cols, "west": 0.0, "north": rows * 50.0, "columns": columns,
                "capsule": {"max_slope": 45.0, "actor_height": 120.0}, "player": at(player, 0),
                "toward": {"at": at(toward, 0)} if toward else None, "navmesh": {}, "obstacles": []}

    def test_a_player_walks_a_floor_and_a_ramp_but_not_up_a_wall_or_under_a_low_roof(self):
        from coop_harness import terrain
        scan = self.scan(["0000#", "0246#", "0   0", "00000"], low={(3, 4)})
        reached, blocked = terrain.walk(scan)
        self.assertIn((1, 3), reached)            # 0 -> 20 -> 40 -> 60: each rise within 50 tan 45 + 10
        self.assertEqual(blocked[(0, 4)], "wall")
        self.assertEqual(blocked[(3, 4)], "low")
        self.assertEqual(blocked[(2, 1)], "nothing")
        self.assertEqual(terrain.top_view(scan), ["@...#", ".//.#", ".???,", "....^"])  # , cut off by the low roof

    def test_the_walk_starts_on_the_floor_under_the_player_not_a_canopy_over_it(self):
        from coop_harness import terrain
        scan = self.scan(["00"], low={(0, 0)})  # the player's floor reads low: something stands over it
        scan["columns"][0].insert(0, [225, 0.96, 0, 13, -1])  # a tree's flat branches
        reached, _ = terrain.walk(scan)
        self.assertEqual(reached, {(0, 0): 0, (0, 1): 0})

    def test_the_floor_under_a_kettle_is_no_place_to_stand(self):
        from coop_harness import terrain
        scan = self.scan(["00000"] * 5)
        scan["cell"], scan["capsule"]["radius"] = 20.0, 18.0
        scan["west"], scan["north"], scan["player"] = 0.0, 100.0, [10, 90, 0]
        # The inn's columns (20261218-041954): a ray drops into the open kettle and meets its bottom, then the floor.
        # The floor's headroom ray starts at the bottom's height and misses it (-1).
        scan["columns"][2 * 5 + 3] = [[5, 1.0, 0x60209, 4, -1, True], [0, 1.0, 0x600A1, 1, -1, False]]
        self.assertEqual(terrain.standable(scan, 2, 3, 120.0), [5])
        self.assertEqual(terrain.standable(scan, 2, 3, 0), [5, 0])  # where a player already stands
        spots = terrain.open_floors(scan)
        for cell in ((2, 3), (2, 2), (1, 3), (1, 2)):  # in it, and where the capsule would reach it
            self.assertNotIn(cell, spots)
        for cell in ((2, 1), (0, 0), (0, 3)):
            self.assertIn(cell, spots)
        scan["columns"][2 * 5 + 3][0][5] = False  # a doorstep of that height is ground
        self.assertIn((2, 2), terrain.open_floors(scan))

    def test_the_way_to_the_navmesh_goes_round_the_wall_of_a_nook(self):
        from coop_harness import terrain
        scan = self.scan(["000", "#00", "0#0"], player=(2, 0))  # the player's nook: a wall north, a wall east
        scan["columns"][2 * 3 + 0] = [[0, 1.0, 0, 30, -1]]
        scan["columns"][2 * 3 + 1] = [[500, 1.0, 0, 30, -1]]
        scan["columns"][1 * 3 + 0] = [[500, 1.0, 0, 30, -1]]
        self.assertIsNone(terrain.route_to_navmesh(scan))  # walled in: no way out
        scan = self.scan(["000", "000", "0#0"], player=(2, 0))
        scan["columns"][2 * 3 + 1] = [[500, 1.0, 0, 30, -1]]
        scan["navmesh"] = {"piece": [0, 0, 0, -1, 0, 0, -1, -1, -1], "z": [0, 0, 0, None, 0, 0, None, None, None]}
        route = terrain.route_to_navmesh(scan, inside=0)
        self.assertEqual([terrain.cell_of(scan, at) for at in route], [(2, 0), (1, 0), (1, 1)])  # up, round the wall, onto it

    def test_a_refused_walk_the_search_paths_runs_its_path_s_start_by_input(self):
        from coop_harness.actions.play_verbs import PlayerVerbs, path_start
        path = [[0, 0, 0], [60, 0, 0], [120, 0, 0], [240, 0, 0], [900, 0, 0]]
        self.assertEqual(path_start({"built": True, "path": path}), {"route": [[60, 0, 0], [120, 0, 0]], "to": [240, 0, 0], "gap": 0.0})
        self.assertIsNone(path_start({"built": False, "path": path}))
        ctx = Mock()
        ctx.resolve.return_value = 0xB6FE4
        ctx.my_position.side_effect = lambda instance: [3300.0, 0.0, 0.0] if ctx.cross.called and ctx.path_leg.call_count > 1 else [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [3339.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.side_effect = lambda *a: "arrived" if ctx.cross.called else "refused"  # refused by the door
        ctx.path_probe.return_value = {"built": True, "path": path, "path_length": 3400}
        self.assertTrue(PlayerVerbs.walk_to(ctx, "", "enemy_1", 100.0, straight=False)["pathed"])
        ctx.cross.assert_called_once()

    def test_with_no_search_path_the_triangles_way_gives_the_first_stretch(self):
        from coop_harness.actions.play_verbs import path_start
        way = [[0, 0, 0], [100, 0, 0], [250, 0, 0], [900, 0, 0]]
        self.assertEqual(path_start({"built": False, "linked": True, "way": way})["to"], [250, 0, 0])
        self.assertIsNone(path_start({"built": False, "linked": False, "way": way}))

    def test_a_way_onto_the_navmesh_runs_corner_to_corner(self):
        from coop_harness.actions.play_verbs import turning_points
        route = [[0, 0, 0], [0, 20, 0], [0, 40, 0], [20, 40, 0], [40, 40, 0], [40, 60, 0]]
        self.assertEqual(turning_points(route), [[0, 40, 0], [40, 40, 0], [40, 60, 0]])

    def test_a_walk_off_the_navmesh_steps_onto_it_before_pathing(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0xB6CE1
        ctx.my_position.side_effect = lambda instance: [950.0, 0.0, 0.0] if ctx.path_leg.called else [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "arrived"
        nook = {"resolved": True, "at": [0, 0, 0], "point": [59, 0, 0]}
        ctx.path_probe.side_effect = lambda *a: {"built": True} if ctx.step_onto_navmesh.called else {"built": False, "start": nook}
        ctx.step_onto_navmesh.return_value = True
        self.assertTrue(PlayerVerbs.walk_to(ctx, "", "enemy_1", 100.0, straight=False)["pathed"])
        ctx.step_onto_navmesh.assert_called_once_with("")

    def test_a_drop_is_not_walked_down(self):
        from coop_harness import terrain
        scan = self.scan(["99", "90"], player=(0, 0))
        reached, blocked = terrain.walk(scan)
        self.assertNotIn((1, 1), reached)
        self.assertEqual(blocked[(1, 1)], "drop")

    def test_the_summary_says_how_far_short_of_the_target_the_walk_ends(self):
        from coop_harness import terrain
        scan = self.scan(["00#00"], toward=(0, 4))
        self.assertIn("the target is not: the nearest walkable cell is 150 units from it", terrain.summary(scan))
        scan = self.scan(["00000"], toward=(0, 4))
        self.assertIn("the target is walkable from here", terrain.summary(scan))

    def test_a_target_on_a_floor_stacked_over_the_walked_one_is_not_walkable(self):
        from coop_harness import terrain
        scan = self.scan(["00"], toward=(0, 1))
        scan["columns"][1].insert(0, [500, 1.0, 0, 30, -1])  # a ledge 500 up over the floor walked
        scan["toward"]["at"][2] = 500
        self.assertIn("the target is not", terrain.summary(scan))

    def test_the_side_view_draws_the_floor_from_the_player_to_the_target(self):
        from coop_harness import terrain
        rows = terrain.side_view(self.scan(["00#00"], toward=(0, 4)))
        self.assertEqual(rows[1], "z    500   x  ")  # the block's top, not walkable
        self.assertEqual(rows[-2], "z      0 @= xT")  # walked, then floor past the block not reached


class PlaythroughFlows(unittest.TestCase):
    """docs/design/playthrough-flows.md: the verdict, resuming and the report, without Skyrim."""

    def test_a_refused_path_says_where_its_ends_landed(self):
        from coop_harness.actions.play_verbs import probe_line
        end = lambda navmesh, at, point: {"resolved": True, "navmesh": navmesh, "triangle": 7, "at": at, "point": point}
        probe = {"built": False, "incomplete": False, "virtual_nodes": 0, "nodes": 0,
                 "start": end("B6C01", [0, 0, 0], [0, 0, 0]), "goal": {"resolved": False}}
        self.assertEqual(probe_line(probe), "engine search none (0 nodes), start navmesh B6C01 tri 7 (0 off), goal on no navmesh")
        probe["goal"] = end("B6C02", [0, 0, 100], [0, 0, 40])
        self.assertIn("goal navmesh B6C02 tri 7 (60 off)", probe_line(probe))
        probe.update(same_navmesh=True, linked=True, hops=12, closed_doors_on_way=1, ledges_on_way=2, obstacles=3)
        self.assertTrue(probe_line(probe).endswith("; triangles join in 12 (1 closed doors, 2 ledges on the way), 3 obstacles; "
                                                   "doors: start's piece none, goal's none, closed none"))
        probe.update(linked=False, goal_piece=4, goal_piece_exits=0)
        self.assertIn("; no triangles join them (the goal's piece: 4 triangles, 0 links out)", probe_line(probe))
        probe["obstacle_refs"] = [{"ref": "FF000A1", "role": "copy", "actor": True, "on_navmesh": True, "distance": 120.4},
                                  {"ref": "B6D00", "actor": False, "on_navmesh": True, "distance": 900},
                                  {"ref": "1A2B", "actor": True, "on_navmesh": False, "distance": 50}]
        self.assertIn(", 3 obstacles (FF000A1 copy 120 away, B6D00 900 away); doors", probe_line(probe))
        probe["crossing"] = {"route": [[0, 0, 0], [100, 0, 0], [200, 0, 0], [300, 0, 0]], "to": [420, 0, 30], "gap": 120.0}
        self.assertTrue(probe_line(probe).endswith("; crossable by input: a 120-unit step after 4 waypoints"))
        self.assertEqual(probe_line({}), "no path probe")

    def test_a_crossing_keeps_waypoints_apart_and_ends_across_the_cut(self):
        from coop_harness.actions.play_verbs import crossing_points
        crossing = {"route": [[0, 0, 0], [10, 0, 0], [100, 0, 0], [110, 0, 0]], "to": [230, 0, 30], "gap": 120.0}
        self.assertEqual(crossing_points(crossing), [[0, 0, 0], [100, 0, 0], [110, 0, 0], [230, 0, 30]])

    def flow_ctx(self, desyncs=None):
        ctx = MagicMock()
        ctx.failure.side_effect = lambda *args: TestFailure(*args)
        ctx.CURRENT_STEP = {}
        ctx.wait_for.side_effect = lambda what, predicate, seconds: predicate() or (_ for _ in ()).throw(TestFailure(what))
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.player_cell.return_value = 0x1234
        ctx.player_snapshot.return_value = {"placement": {"cell": 0x1234, "worldspace": 0}}
        ctx.takes_input.return_value = True
        ctx.actor_row.return_value = {"state": {}}
        ctx.game.return_value.read_status.return_value = {"network": {"round_trips": {"1": 20}}}
        ctx.game.return_value.rpc.return_value = {"perf": {"frame_ms": {"p99": 30.0, "max": 80.0}}}
        ctx.worlds.return_value = ({}, {})
        ctx.lasting_desyncs.side_effect = lambda known=(): {k: v for k, v in (desyncs or {}).items() if k not in known}
        ctx.keep_failure.return_value = Path("/results/at-failure.json")
        return ctx

    def flow(self, *steps):
        return argparse.Namespace(NAME="test-flow", DOC="A test flow.", BOOT={"save": "LateX"}, STEPS=list(steps))

    def test_what_players_see_is_visible_and_the_rest_cosmetic(self):
        from coop_harness.comparisons import actor_of, classify_problem
        who = "Faendal [host 0001348C, sid 5]"
        self.assertEqual(classify_problem(f"{who} state.dead"), "visible")
        self.assertEqual(classify_problem(f"{who} equipment"), "visible")
        self.assertEqual(classify_problem(f"{who} placement.position"), "visible")
        self.assertEqual(classify_problem(f"{who} missing"), "visible")
        self.assertEqual(classify_problem("Rabbit [client FF000812, sid 9] orphan"), "visible")
        self.assertEqual(classify_problem(f"{who} copy body: floats # units above the floor"), "visible")
        self.assertEqual(classify_problem(f"{who} ai_state.head_track"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} identity.level"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} identity.race"), "visible")
        self.assertEqual(classify_problem(f"{who} state.hands"), "visible")
        self.assertEqual(classify_problem(f"{who} values.stamina"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} placement.rotation"), "cosmetic")
        self.assertEqual(classify_problem(f"{who} state.dead", distance=5000), "cosmetic")
        self.assertEqual(actor_of("Rabbit [client FF000812, sid 9] orphan"), ("client", 0xFF000812))

    def test_from_a_step_boots_the_checkpoint_before_it(self):
        from coop_harness.flows.flow import Step, resumable, start_index
        steps = [Step("a", None, checkpoint=True), Step("b", None), Step("c", None, checkpoint=True), Step("d", None)]
        self.assertEqual(start_index(steps, None), (0, None))
        self.assertEqual(start_index(steps, "b"), (1, "a"))
        self.assertEqual(start_index(steps, "d"), (3, "c"))
        with self.assertRaises(ValueError):
            start_index(steps, "c")  # b saved nothing
        with self.assertRaises(ValueError):
            start_index(steps, "zz")
        self.assertEqual([resumable(steps, s.name) for s in steps], [False, True, False, True])

    def test_a_failed_check_stops_the_flow_and_names_the_step(self):
        from coop_harness.flows.flow import Step, run_flow, summary, verdict
        ctx = self.flow_ctx()
        played = []
        def wrong(ctx):
            raise ctx.failure("quest not at stage 10")
        flow = self.flow(Step("arrive", lambda c: played.append("arrive"), checkpoint=True),
                         Step("talk", lambda c: played.append("talk"), [wrong]),
                         Step("leave", lambda c: played.append("leave")))
        results = run_flow(ctx, flow)
        self.assertEqual(played, ["arrive", "talk"])
        self.assertEqual([(r.name, r.verdict) for r in results], [("arrive", "PASS"), ("talk", "FAIL")])
        self.assertIn("quest not at stage 10", results[1].error)
        ctx.checkpoint.assert_called_once_with("flow-test-flow-arrive")
        self.assertEqual(verdict(results, flow.STEPS), "FAIL")
        text = summary(flow, results)
        self.assertIn("- talk: FAIL", text)
        self.assertIn("- leave: NOT RUN", text)
        self.assertIn("flows test-flow --from talk", text)
        self.assertIn(str(Path("/results/at-failure.json")), text)

    def test_a_game_gone_while_comparing_copies_fails_that_step(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.lasting_desyncs.side_effect = [{}, TestFailure("guest's world is gone")]  # gone after the start
        results = run_flow(ctx, self.flow(Step("arrive", lambda c: None), Step("talk", lambda c: None)))
        self.assertEqual([(r.name, r.verdict) for r in results], [("arrive", "FAIL")])
        self.assertIn("world is gone", results[0].error)
        ctx.keep_failure.assert_called_once()

    def test_a_difference_players_see_fails_the_step_and_the_flow_goes_on(self):
        from coop_harness.flows.flow import Step, run_flow, verdict
        later = {}
        ctx = self.flow_ctx(later)
        def appear(ctx):  # after the flow's start: new
            later["Rabbit [client FF000812, sid 9] orphan"] = "a rabbit with no owner"
            later["Faendal [host 0001348C, sid 5] animation.head_track"] = "head track differs"
        flow = self.flow(Step("arrive", lambda c: None), Step("walk", appear), Step("talk", lambda c: None))
        results = run_flow(ctx, flow)
        self.assertEqual([r.verdict for r in results], ["PASS", "SEEN", "PASS"])  # reported once, where it appeared
        self.assertEqual(results[1].visible, ["a rabbit with no owner"])
        self.assertEqual(results[1].cosmetic, ["head track differs"])
        self.assertEqual(verdict(results, flow.STEPS), "FAIL")

    def test_a_failed_sees_check_marks_the_step_seen_and_goes_on(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        def corpse(ctx):
            raise ctx.failure("enemy_1: holds differently: 37C1B: 0 (host) vs 2 (guest)")
        results = run_flow(ctx, self.flow(Step("loot", lambda c: None, sees=[corpse]), Step("leave", lambda c: None)))
        self.assertEqual([r.verdict for r in results], ["SEEN", "PASS"])
        self.assertIn("37C1B", results[0].visible[0])

    def test_a_refused_checkpoint_fails_its_step_naming_the_menus(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.checkpoint.side_effect = TestFailure("Timed out after 20s: the checkpoint and its co-save are written")
        ctx.menus.side_effect = lambda game: {"HUD Menu", "Training Menu"} if game == "" else {"HUD Menu"}
        results = run_flow(ctx, self.flow(Step("faendal", lambda c: None, checkpoint=True), Step("trader", lambda c: None)))
        self.assertEqual([(r.name, r.verdict) for r in results], [("faendal", "FAIL")])
        self.assertIn("Training Menu", results[0].error)

    def test_a_cosmetic_difference_alone_passes(self):
        from coop_harness.flows.flow import Step, run_flow, verdict
        later = {}
        ctx = self.flow_ctx(later)
        flow = self.flow(Step("walk", lambda c: later.update({"Faendal [host 0001348C, sid 5] animation.head_track": "x"})))
        self.assertEqual(verdict(run_flow(ctx, flow), flow.STEPS), "PASS")

    def test_health_fails_a_step_that_left_the_party_apart_or_stuck(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.player_snapshot.side_effect = lambda game: {"placement": {"cell": 1 if game else 2, "worldspace": 0}}
        results = run_flow(ctx, self.flow(Step("split", lambda c: None)))
        self.assertIn("different places", results[0].error)  # two interiors
        ctx = self.flow_ctx()
        ctx.player_snapshot.side_effect = lambda game: {"placement": {"cell": 1 if game else 2, "worldspace": 0x3C}}
        self.assertEqual(run_flow(ctx, self.flow(Step("outdoors", lambda c: None)))[0].verdict, "PASS")  # neighbouring cells
        ctx = self.flow_ctx()
        ctx.takes_input.side_effect = lambda game: game == ""
        ctx.menus.return_value = {"HUD Menu", "Dialogue Menu"}
        results = run_flow(ctx, self.flow(Step("stuck", lambda c: None)))
        self.assertIn("[client] stuck", results[0].error)
        ctx = self.flow_ctx()
        results = run_flow(ctx, self.flow(Step("in", lambda c: None, allow=frozenset({"together"}))))
        ctx.both_see_each_other.assert_not_called()

    def test_a_hang_fails_the_step(self):
        from coop_harness.flows.flow import Step, run_flow
        ctx = self.flow_ctx()
        ctx.game.return_value.rpc.return_value = {"perf": {"frame_ms": {"p99": 40.0, "max": 4200.0}}}
        self.assertIn("hang", run_flow(ctx, self.flow(Step("walk", lambda c: None)))[0].error)

    def test_every_flow_lists_resumable_steps(self):
        from coop_harness.flows import flows
        from coop_harness.flows.flow import start_index
        for name, flow in flows().items():
            self.assertTrue(flow.STEPS and flow.BOOT.get("save"), name)
            for step in flow.STEPS[1:]:
                if flow.STEPS[flow.STEPS.index(step) - 1].checkpoint:
                    start_index(flow.STEPS, step.name)


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class DuoLockTests(unittest.TestCase):
    """The duo's lock (coop_harness/duo_lock.py) with contending processes in a temp home and fake games."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        self.stops = self.home / "stops.txt"
        self.script = self.home / "contender.py"
        self.script.write_text(CONTENDER)

    def lock(self, worktree="/wt/main", name="main", **kwargs):
        from coop_harness.duo_lock import DuoLock
        lock = DuoLock(self.home, worktree, name, out=io.StringIO(), **kwargs)
        self.addCleanup(lock.release)
        return lock

    def test_a_hold_freed_elsewhere_is_claimed_again(self):
        """An MCP session's hold freed by this checkout's `stop` (or a flow's end): its next claim holds again
        instead of trusting its stale role (the harness then refused its commands: 'holds no duo')."""
        session = self.lock()
        self.assertEqual(session.acquire("repro", timeout=1), "holder")
        with self.lock()._state() as state:
            state["holder"] = None  # as release_checkout leaves it
        self.assertFalse(session.still_held())
        self.assertEqual(session.acquire("repro", timeout=1), "holder")
        self.assertTrue(session.still_held())

    def contender(self, name):
        """Another agent's process wanting the duo, from its own worktree."""
        process = subprocess.Popen([sys.executable, str(self.script), str(Path(__file__).resolve().parent),
                                    str(self.home), f"/wt/{name}", name, str(self.stops)],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.addCleanup(self.end, process)
        return process

    @staticmethod
    def end(process):
        if process.poll() is None:
            process.kill()
        process.wait()
        for pipe in filter(None, (process.stdin, process.stdout)):
            with contextlib.suppress(OSError):
                pipe.close()

    @staticmethod
    def line(process, timeout=10):
        """The process's next output line, or None if it printed none in time (it is still waiting)."""
        import select
        ready, _, _ = select.select([process.stdout], [], [], timeout)
        return process.stdout.readline().strip() if ready else None

    def until(self, condition, what):
        import time
        deadline = time.monotonic() + 10
        while not condition():
            if time.monotonic() > deadline:
                self.fail(f"never happened: {what}")
            time.sleep(0.02)

    def queue(self):
        return [entry["name"] for entry in self.lock().status()["queue"]]

    def holder(self):
        holder = self.lock().status()["holder"]
        return holder and holder["name"]

    def test_two_processes_contend_and_the_second_gets_it_when_the_first_releases(self):
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        second = self.contender("second")
        self.until(lambda: self.queue() == ["second"], "second queued")
        self.assertIsNone(self.line(second, timeout=0.3))
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(self.line(first), "released")
        self.assertEqual(self.line(second), "role holder")
        self.assertEqual(self.holder(), "second")
        self.assertFalse(self.stops.exists())  # a release, not a takeover: nothing to stop
        log = (self.home / "DUO.md").read_text()
        self.assertIn("first (/wt/first): first. done", log)
        self.assertIn("## Now\n\nsecond (worktree /wt/second)", log)

    def test_waiters_get_it_in_arrival_order(self):
        holder = self.contender("holder")
        self.assertEqual(self.line(holder), "role holder")
        waiters = []
        for name in ("b", "c", "d"):
            waiters.append(self.contender(name))
            self.until(lambda name=name: self.queue()[-1:] == [name], f"{name} queued")
        self.assertEqual(self.queue(), ["b", "c", "d"])
        previous = holder
        for waiter in waiters:
            previous.stdin.write("\n")
            previous.stdin.flush()
            self.assertEqual(self.line(waiter), "role holder")
            previous = waiter
        self.assertEqual(self.queue(), [])

    def test_a_killed_holder_frees_it_and_the_next_stops_its_games(self):
        victim = self.contender("victim")
        self.assertEqual(self.line(victim), "role holder")
        heir = self.contender("heir")
        self.until(lambda: self.queue() == ["heir"], "heir queued")
        victim.kill()
        self.assertEqual(self.line(heir), "role holder")
        self.assertEqual(self.stops.read_text(), "/wt/victim\n")
        self.assertIn("Stale (process ended); games stopped, taken over by heir", (self.home / "DUO.md").read_text())

    def test_a_dead_pid_in_the_state_is_taken_over_after_its_fake_game_is_stopped(self):
        import json
        import time
        game = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
        self.addCleanup(self.end, game)
        (self.home / "duo.json").write_text(json.dumps({"holder": {
            "id": "old", "name": "gone", "worktree": "/wt/gone", "pid": 999999, "since": time.time() - 9000,
            "what": "scenario x", "token": str(self.home / "duo-tokens/old.lock"), "stop": ["stop-gone"]}, "queue": []}))
        stopped = []

        def stop(command, worktree):
            stopped.append((command, worktree))
            game.kill()
            return game.wait() is not None

        lock = self.lock("/wt/new", "new", stop=stop)
        self.assertEqual(lock.acquire("a repro", wait=False), "holder")
        self.assertIsNotNone(game.poll())
        # The stale holder's checkout is gone: this checkout's stop path runs instead of its own.
        self.assertEqual(stopped, [(lock.stop_command, "/wt/gone")])
        self.assertEqual(self.holder(), "new")

    def test_a_stale_holder_whose_games_will_not_stop_is_not_taken_over(self):
        from coop_harness.duo_lock import DuoBusy
        victim = self.contender("victim")
        self.assertEqual(self.line(victim), "role holder")
        victim.kill()
        victim.wait()
        lock = self.lock("/wt/new", "new", stop=lambda command, worktree: False)
        with self.assertRaisesRegex(DuoBusy, "would not stop"):
            lock.acquire("x", wait=False)
        self.assertEqual(self.queue(), [])

    def test_the_same_checkout_joins_the_hold_and_others_wait(self):
        from coop_harness.duo_lock import DuoBusy
        holder = self.lock("/wt/a", "a")
        self.assertEqual(holder.acquire("duo --keep-running"), "holder")
        joiner = self.lock("/wt/a", "a")
        self.assertEqual(joiner.acquire("scenario x"), "joined")
        with self.assertRaisesRegex(DuoBusy, "held by a .*number 1 in the queue"):
            self.lock("/wt/b", "b").acquire("y", wait=False)
        self.assertEqual(self.queue(), [])  # no place kept without keep_place
        holder.release("done")
        self.assertEqual(self.holder(), None)

    def test_an_mcp_session_holds_it_across_calls_until_duo_stop(self):
        from coop_harness.actions import repro
        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = self.lock("/wt/mcp", "repro-mcp")
        self.assertEqual(session.duo_claim("repro-mcp", "repro session in QASmoke"), "holder")
        self.assertEqual(session.duo_claim("repro-mcp", "again"), "holder")  # a later call: still ours
        other = self.contender("other")
        self.until(lambda: self.queue() == ["other"], "other queued")
        with patch.object(Session, "stop_duo") as stop, patch.object(repro.ReproActions, "our_skyrims", return_value=[]):
            self.assertEqual(session.duo_free("repro-mcp", "done"), "freed")
        stop.assert_called_once()
        self.assertEqual(self.line(other), "role holder")
        with self.assertRaisesRegex(TestFailure, "not ours to stop"), patch.object(Session, "stop_duo") as stop:
            session.duo_free("repro-mcp", "again")
        stop.assert_not_called()

    def test_a_busy_mcp_start_keeps_its_place_for_the_next_call(self):
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = self.lock("/wt/mcp", "repro-mcp")
        with self.assertRaisesRegex(TestFailure, "number 1 in the queue"):
            session.duo_claim("repro-mcp", "x", wait_seconds=0, keep_place=True)
        late = self.contender("late")
        self.until(lambda: self.queue() == ["repro-mcp", "late"], "late queued behind the session")
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(session.duo_claim("repro-mcp", "x", wait_seconds=10, keep_place=True), "holder")
        self.assertIsNone(self.line(late, timeout=0.3))

    def age_place(self, name, seconds):
        """Backdates a queue place's last poll, as if its owner had gone quiet."""
        with self.lock()._state() as state:
            for entry in state["queue"]:
                if entry["name"] == name:
                    entry["polled"] -= seconds

    def test_duo_free_on_a_queue_place_leaves_the_queue_and_stops_nothing(self):
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = self.lock("/wt/mcp", "repro-mcp")
        with self.assertRaisesRegex(TestFailure, "number 1 in the queue"):
            session.duo_claim("repro-mcp", "x", wait_seconds=0, keep_place=True)
        self.contender("late")
        self.until(lambda: self.queue() == ["repro-mcp", "late"], "late queued behind the session")
        with patch.object(Session, "stop_duo") as stop:
            self.assertEqual(session.duo_free("repro-mcp", "done"), "left the queue, was number 1")
        stop.assert_not_called()
        self.assertEqual(self.queue(), ["late"])
        self.assertEqual(self.holder(), "first")
        self.assertIsNone(session.DUO_LOCK.role)

    def test_a_queue_head_that_stopped_polling_is_skipped(self):
        from coop_harness.duo_lock import DuoBusy
        with patch.dict(os.environ, {"COOP_DUO_POLL_SECONDS": "0.1"}):
            first = self.contender("first")
            self.assertEqual(self.line(first), "role holder")
            head = self.lock("/wt/head", "head")
            with self.assertRaises(DuoBusy):
                head.acquire("x", wait=False, keep_place=True)  # alive, and never calls again
            behind = self.contender("behind")
        self.until(lambda: self.queue() == ["head", "behind"], "behind queued")
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(self.line(first), "released")
        self.assertIsNone(self.line(behind, timeout=0.5))  # the head's turn: it may still call
        self.age_place("head", 600)
        self.assertEqual(self.line(behind), "role holder")
        self.assertEqual(self.queue(), [])
        self.assertIn("head (/wt/head): x. Dropped from the queue: no poll for 10m", (self.home / "DUO.md").read_text())
        self.assertIsNone(head.poll_place())
        with self.assertRaisesRegex(DuoBusy, "number 1 in the queue"):  # back, at the end
            head.acquire("x", wait=False, keep_place=True)

    def test_a_waiter_still_polling_keeps_its_place(self):
        from coop_harness import duo_lock
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        with patch.dict(os.environ, {"COOP_DUO_POLL_SECONDS": "0.1"}):
            waiter = self.contender("waiter")
        self.until(lambda: self.queue() == ["waiter"], "waiter queued")
        with patch.object(duo_lock, "QUEUE_STALE_MINUTES", 0.02):  # 1.2 s
            time.sleep(2)
            self.assertEqual(self.queue(), ["waiter"])
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(self.line(waiter), "role holder")

    def test_a_repeated_mcp_call_renews_its_place(self):
        from coop_harness.duo_lock import DuoBusy, polled
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        lock = self.lock("/wt/mcp", "repro-mcp")
        with self.assertRaises(DuoBusy):
            lock.acquire("x", wait=False, keep_place=True)
        renewals = (lock.poll_place, lambda: self.assertRaises(DuoBusy, lock.acquire, "x", wait=False, keep_place=True))
        for renew in renewals:
            self.age_place("repro-mcp", 60)
            before = polled(self.lock().status()["queue"][0])
            renew()
            self.assertGreater(polled(self.lock().status()["queue"][0]), before + 30)

    def test_a_stuck_place_is_dropped_by_hand_by_name_or_id_never_a_shared_name(self):
        from coop_harness.duo_lock import DuoBusy
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        one, two = self.lock("/wt/one", "repro-mcp"), self.lock("/wt/two", "repro-mcp")
        for lock in (one, two):
            with self.assertRaises(DuoBusy):
                lock.acquire("x", wait=False, keep_place=True)
        admin = self.lock()
        self.assertEqual(len(admin.drop_queued("repro-mcp")), 2)
        self.assertEqual(self.queue(), ["repro-mcp", "repro-mcp"])
        self.assertEqual(admin.drop_queued("nobody"), [])
        self.assertEqual(admin.drop_queued(one.id)[0]["worktree"], "/wt/one")
        self.assertEqual([entry["worktree"] for entry in admin.status()["queue"]], ["/wt/two"])
        self.assertEqual(len(admin.drop_queued("repro-mcp")), 1)
        self.assertEqual(self.queue(), [])

    def test_a_hold_whose_games_run_goes_to_a_keeper_until_stop(self):
        keeper_script = self.home / "keeper.py"
        keeper_script.write_text(
            "import sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness.duo_lock import DuoLock\n"
            "lock = DuoLock(sys.argv[2], '/wt/k', 'k')\n"
            "def ready():\n    print('ready', flush=True)\n"
            "lock.keep(sys.argv[3], lambda: True, check_seconds=0.05, ready=ready)\n")
        lock = self.lock("/wt/k", "k")
        lock.acquire("duo --keep-running")
        self.assertTrue(lock.park([sys.executable, str(keeper_script), str(Path(__file__).resolve().parent),
                                   str(self.home)]))
        self.assertIsNone(lock.role)
        status = self.lock().status()["holder"]
        self.assertTrue(status["keeper"] and status["alive"])
        other = self.contender("other")
        self.until(lambda: self.queue() == ["other"], "other queued")
        self.assertTrue(self.lock("/wt/k", "k").release_checkout("Stopped"))
        self.assertEqual(self.line(other), "role holder")

    def kept_pair(self):
        """A `run` of /wt/k that kept its pair: its hold marked kept and parked with a keeper whose stops are
        recorded."""
        keeper_script = self.home / "kept.py"
        keeper_script.write_text(
            "import sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness.duo_lock import DuoLock\nfrom duo import ready\n"
            "lock = DuoLock(sys.argv[2], '/wt/k', 'k')\n"
            "lock.keep(sys.argv[3], lambda: True, check_seconds=0.05, ready=ready)\n")
        stop = f"print('Stopped'); open({str(self.stops)!r}, 'a').write('stopped\\n')"  # prints, as coop_test.py stop does
        lock = self.lock("/wt/k", "k", stop_command=[sys.executable, "-c", stop])
        lock.acquire("run a b", batch=True)
        lock.mark_kept()
        self.assertTrue(lock.park([sys.executable, str(keeper_script), str(Path(__file__).resolve().parent),
                                   str(self.home)]))
        holder = self.lock().status()["holder"]
        self.assertTrue(holder["kept"] and holder["keeper"] and holder["alive"])
        self.addCleanup(self.end_keeper, holder["pid"])
        return holder

    @staticmethod
    def end_keeper(pid):
        import signal
        with contextlib.suppress(ProcessLookupError):
            os.kill(pid, signal.SIGTERM)
        with contextlib.suppress(ChildProcessError):
            os.waitpid(pid, 0)

    def test_a_kept_pair_is_freed_as_soon_as_anyone_queues(self):
        from coop_harness.duo_lock import DuoLock
        holder = self.kept_pair()
        self.assertIn("[kept pair, idle 0m]", DuoLock.describe(holder))
        other = self.contender("other")
        self.assertEqual(self.line(other), "role holder")
        self.assertEqual(self.stops.read_text(), "stopped\n")
        self.assertIn("Kept pair freed for other, who queued; keeper stopped its games",
                      (self.home / "DUO.md").read_text())

    def test_the_next_run_of_its_checkout_takes_a_kept_pair_over(self):
        holder = self.kept_pair()
        run = self.lock("/wt/k", "k")
        self.assertEqual(run.acquire("run c d", batch=True), "joined")
        self.assertTrue(run.take_kept())
        self.assertEqual(run.role, "holder")
        self.until(lambda: not Path(holder["token"]).exists() or not __import__("coop_harness.duo_lock").duo_lock
                   .alive(holder["token"]), "the keeper ended")
        now = self.lock().status()["holder"]
        self.assertEqual((now["id"], now["what"], now.get("kept")), (run.id, "run c d", None))
        self.assertFalse(self.stops.exists())  # the games were left for the run
        mcp = self.lock("/wt/k", "k")
        self.assertEqual(mcp.acquire("repro session", wait=False), "joined")
        self.assertFalse(mcp.take_kept())  # a hold that is not a kept pair's stays its own

    def test_a_kept_pair_being_stopped_cannot_be_taken(self):
        self.kept_pair()
        with self.lock()._state() as state:
            state["holder"]["stopping"] = True
        run = self.lock("/wt/k", "k")
        self.assertEqual(run.acquire("run c", batch=True), "joined")
        self.assertFalse(run.take_kept())
        self.assertEqual(run.role, "joined")

    def test_when_a_keeper_stops_its_games(self):
        from coop_harness.duo_lock import IDLE_MINUTES, KEPT_IDLE_MINUTES, keeper_stop
        now = 10_000.0
        kept = {"kept": True, "since": now - 3600, "last_used": now - 60}
        plain = {"since": now - 3600, "last_used": now - 60}
        waiter = [{"name": "other"}]
        self.assertIsNone(keeper_stop(kept, [], False, now))
        self.assertEqual(keeper_stop(kept, waiter, False, now), "Kept pair freed for other, who queued")
        self.assertIsNone(keeper_stop(kept, waiter, True, now))  # a run of its checkout is using it
        self.assertIsNone(keeper_stop(plain, waiter, False, now))  # a keeper's own cap does that (over_cap)
        idle = {**kept, "last_used": now - KEPT_IDLE_MINUTES * 60 - 1}
        self.assertEqual(keeper_stop(idle, [], False, now), f"Idle {KEPT_IDLE_MINUTES:.0f} min")
        self.assertIsNone(keeper_stop({**plain, "last_used": idle["last_used"]}, [], False, now))
        self.assertTrue(keeper_stop({**plain, "last_used": now - IDLE_MINUTES * 60 - 1}, [], False, now))

    def capped_pair(self, capped=True, held_minutes=20, waited_minutes=20):
        """An MCP-like hold on /wt/a and /wt/b first in line, with their ages set back; b's stops recorded."""
        from coop_harness.duo_lock import DuoBusy
        stops = []
        holder = self.lock("/wt/a", "a")
        self.assertEqual(holder.acquire("repro session", capped=capped), "holder")
        waiter = self.lock("/wt/b", "b", stop=lambda command, worktree: stops.append(worktree) or True)
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        with holder._state() as state:
            state["holder"]["since"] -= held_minutes * 60
            state["queue"][0]["since"] -= waited_minutes * 60
        return holder, waiter, stops

    def test_an_interactive_hold_goes_to_the_first_in_line_at_its_cap(self):
        """An agent holding the duo while it reads code: 15 min with someone waiting, and the waiter takes it."""
        holder, waiter, stops = self.capped_pair()
        self.assertEqual(waiter.acquire("repro session", wait=False), "holder")
        self.assertEqual(stops, ["/wt/a"])
        self.assertFalse(holder.still_held())
        self.assertIn("(cap 15 min); games stopped, taken by b", (self.home / "DUO.md").read_text())

    def test_the_cap_counts_from_when_someone_started_waiting(self):
        from coop_harness.duo_lock import DuoBusy
        holder, waiter, stops = self.capped_pair(held_minutes=40, waited_minutes=5)
        with self.assertRaises(DuoBusy) as busy:
            waiter.acquire("repro session", wait=False, keep_place=True)
        self.assertIn("yours in 10 min at most", str(busy.exception))
        self.assertEqual(stops, [])
        self.assertTrue(holder.still_held())

    def test_a_batch_commands_hold_is_never_capped(self):
        from coop_harness.duo_lock import DuoBusy
        holder, waiter, stops = self.capped_pair(capped=False)
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        self.assertEqual(stops, [])

    def test_a_keepers_hold_is_capped_only_while_no_batch_is_joined(self):
        """duo --keep-running, then a scenario run: the keeper's hold is the batch's while it runs; an MCP join is not."""
        from coop_harness.duo_lock import DuoBusy
        holder, waiter, stops = self.capped_pair(capped=False)
        keeper = subprocess.Popen(["sleep", "60"])  # a capped keeper's process is stopped (SIGTERM) when taken
        self.addCleanup(keeper.wait)
        with holder._state() as state:
            state["holder"].update(keeper=True, pid=keeper.pid)
        mcp = self.lock("/wt/a", "a")
        self.assertEqual(mcp.acquire("repro session", wait=False, capped=True), "joined")
        play = self.lock("/wt/a", "a")  # play --attach: joined, unmarked, runs until Ctrl+C
        self.assertEqual(play.acquire("play --attach", wait=False), "joined")
        batch = self.lock("/wt/a", "a")
        self.assertEqual(batch.acquire("scenario", wait=False, batch=True), "joined")
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        self.assertEqual(stops, [])
        batch.release()
        self.assertEqual(waiter.acquire("repro session", wait=False), "holder")
        self.assertEqual(stops, ["/wt/a"])
        self.assertEqual(keeper.wait(5), -signal.SIGTERM)

    def test_an_mcp_session_stops_a_pair_its_checkouts_run_kept(self):
        """duo_start in a checkout whose last run kept its pair: the session boots its own; duo_stop frees it."""
        from coop_harness.actions.repro import ReproActions
        for start in (True, False):
            with self.subTest(start=start):
                self.kept_pair()
                ctx = MagicMock()
                ctx.duo_lock.return_value = session = self.lock("/wt/k", "k")
                ctx.our_skyrims.return_value = []
                if start:
                    self.assertEqual(ReproActions.duo_claim(ctx, "k", "repro session", capped=True), "holder")
                    self.assertTrue(self.lock().status()["holder"]["capped"])
                else:
                    self.assertEqual(session.acquire("repro session", wait=False), "joined")
                    self.assertEqual(ReproActions.duo_free(ctx, "k", "done"), "freed (the pair a run kept)")
                    self.assertIsNone(self.lock().status()["holder"])
                ctx.stop_kept_pair.assert_called_once()
                session.release()

    def test_duo_stop_after_the_cap_leaves_the_new_holders_games_alone(self):
        from coop_harness.actions.repro import ReproActions
        holder, waiter, _ = self.capped_pair()
        waiter.acquire("repro session", wait=False)
        ctx = MagicMock()
        ctx.duo_lock.return_value = holder
        self.assertIn("games left alone", ReproActions.duo_free(ctx, "a", "done"))
        ctx.stop_duo.assert_not_called()
        self.assertIsNone(holder.role)
        self.assertTrue(waiter.still_held())

    def test_the_view_keeps_other_sections_and_puts_new_log_lines_first(self):
        (self.home / "DUO.md").write_text("# Duo\n\n## Rules\n\nold\n\n## Setup\n\nkeep me\n\n## Now\n\nfree\n\n"
                                          "## Waiting\n\n\n## Log\n\n- old line\n")
        lock = self.lock("/wt/a", "a")
        lock.acquire("x")
        lock.release("done")
        text = (self.home / "DUO.md").read_text()
        self.assertIn("keep me", text)
        self.assertIn("Claiming and freeing are automatic", text)
        self.assertLess(text.index("a (/wt/a): x. done"), text.index("old line"))


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class DuoPairTests(unittest.TestCase):
    """The machine's two duos (coop_harness/pairs.py): nothing done to one waits for, stops or shows in the other."""
    SCRIPTS = Path(__file__).resolve().parent

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        self.stops = []
        two = patch.dict(os.environ, {"COOP_DUO_PAIRS": "2"})
        two.start()
        self.addCleanup(two.stop)

    def lock(self, pair, name="a", **kwargs):
        from coop_harness.duo_lock import DuoLock
        kwargs.setdefault("stop", lambda command, worktree: self.stops.append((command, worktree)) or True)
        lock = DuoLock(self.home, f"/wt/{name}", name, out=io.StringIO(), pair=pair, **kwargs)
        self.addCleanup(lock.release)
        return lock

    def holders(self):
        return [(state := self.lock(pair).status()["holder"]) and state["name"] for pair in (1, 2)]

    def stale(self, pair):
        """A hold on that pair whose process ended and left its games."""
        lock = self.lock(pair, f"gone{pair}", stop_command=[f"stop-gone{pair}"])
        lock.acquire("scenario x")
        lock.token.close()
        return lock

    def test_both_are_held_at_once_and_each_has_its_own_queue(self):
        from coop_harness.duo_lock import DuoBusy
        self.assertEqual(self.lock(1, "a").acquire("x", wait=False), "holder")
        second = self.lock(2, "b")
        self.assertEqual(second.acquire("y", wait=False), "holder")
        waiter = self.lock(2, "c")
        with self.assertRaisesRegex(DuoBusy, "^duo pair 2: held by b .*number 1 in the queue$"):
            waiter.acquire("z", wait=False, keep_place=True)
        self.assertEqual([len(self.lock(pair).status()["queue"]) for pair in (1, 2)], [0, 1])
        second.release()
        self.assertEqual(waiter.acquire("z", wait=False), "holder")
        self.assertEqual(self.holders(), ["a", "c"])
        self.assertEqual(self.stops, [])

    def test_a_busy_pair_names_the_free_one(self):
        from coop_harness.duo_lock import DuoBusy
        self.lock(1, "a").acquire("x")
        with self.assertRaisesRegex(DuoBusy, "pair 2 is free"):
            self.lock(1, "b").acquire("y", wait=False)

    def test_one_duo_at_a_time_unless_the_machine_allows_two(self):
        from coop_harness.duo_lock import DuoBusy
        with patch.dict(os.environ, {"COOP_DUO_PAIRS": "1"}):
            self.lock(1, "a").acquire("x")
            with self.assertRaisesRegex(DuoBusy, "one duo at a time"):
                self.lock(2, "b").acquire("y")
            with self.assertRaises(DuoBusy) as busy:
                self.lock(1, "b").acquire("y", wait=False)
        self.assertNotIn("pair 2", str(busy.exception), "never offered")
        self.assertEqual(self.holders(), ["a", None])

    def test_a_crashed_holders_games_are_stopped_on_its_own_pair_only(self):
        self.stale(1)
        self.stale(2)
        self.assertEqual(self.lock(2, "heir", stop_command=["stop-heir2"]).acquire("y", wait=False), "holder")
        self.assertEqual([worktree for _, worktree in self.stops], ["/wt/gone2"])
        self.assertEqual(self.holders(), ["gone1", "heir"], "pair 1's stale hold waits for pair 1's next holder")

    def test_the_cap_on_one_pair_leaves_the_other_hold_alone(self):
        from coop_harness.duo_lock import DuoBusy
        holds = [self.lock(pair, f"held{pair}") for pair in (1, 2)]
        for hold in holds:
            hold.acquire("repro session", capped=True)
            with hold._state() as state:
                state["holder"]["since"] -= 3600
        waiter = self.lock(2, "w")
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        with waiter._state() as state:
            state["queue"][0]["since"] -= 3600
        self.assertEqual(waiter.acquire("repro session", wait=False), "holder")
        self.assertEqual([worktree for _, worktree in self.stops], ["/wt/held2"])
        self.assertEqual([hold.still_held() for hold in holds], [True, False])

    def test_a_slow_takeover_on_one_pair_does_not_hold_up_the_other(self):
        self.stale(1)
        stopping, finish = threading.Event(), threading.Event()
        heir = self.lock(1, "heir", stop=lambda *_: stopping.set() or finish.wait(10))
        taking = threading.Thread(target=heir.acquire, args=("x",))
        taking.start()
        try:
            self.assertTrue(stopping.wait(10))
            started = time.monotonic()
            self.assertEqual(self.lock(2, "b").acquire("y", wait=False), "holder")
            self.assertLess(time.monotonic() - started, 5)
            self.assertIsNone(heir.role)
        finally:
            finish.set()
            taking.join(10)
        self.assertEqual(heir.role, "holder")

    def test_driving_needs_the_hold_of_that_pair(self):
        from coop_harness.duo_lock import holds_duo
        self.lock(2).acquire("x")
        self.assertEqual([holds_duo(self.home, pair=pair) for pair in (1, 2)], [False, True])

    def test_a_kept_hold_stays_on_its_pair(self):
        keeper = self.home / "keeper.py"
        keeper.write_text("import os, sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness.duo_lock import DuoLock\n"
                          "lock = DuoLock(sys.argv[2], '/wt/k', 'k', pair=int(os.environ['COOP_DUO_PAIR']))\n"
                          "lock.keep(sys.argv[3], lambda: True, check_seconds=0.05, ready=lambda: print('ready', flush=True))\n")
        self.lock(1, "other").acquire("x")
        lock = self.lock(2, "k")
        lock.acquire("duo --keep-running")
        self.assertTrue(lock.park([sys.executable, str(keeper), str(self.SCRIPTS), str(self.home)]))
        self.assertTrue(self.lock(2).status()["holder"]["keeper"])
        self.assertFalse(self.lock(1, "k").release_checkout("Stopped"), "pair 1 is another checkout's")
        self.assertTrue(self.lock(2, "k").release_checkout("Stopped"))
        self.assertEqual(self.holders(), ["other", None])

    def test_an_older_checkouts_lock_shares_pair_1_and_never_sees_pair_2(self):
        """The lock module from before the second pair, from git, beside this one."""
        root = self.SCRIPTS.parent
        old = subprocess.run(["git", "-C", str(root), "show", "3d4661d92:scripts/coop_harness/duo_lock.py"],
                             capture_output=True, text=True)
        if old.returncode:
            self.skipTest("a shallow clone without 3d4661d92")
        (self.home / "old_lock.py").write_text(old.stdout)
        with patch.object(sys, "path", [str(self.home), *sys.path]):
            import old_lock
        self.addCleanup(sys.modules.pop, "old_lock")
        before = old_lock.DuoLock(self.home, "/wt/old", "old", out=io.StringIO(), stop=lambda *_: self.fail("stopped"))
        self.addCleanup(before.release)
        self.lock(2, "new").acquire("y")
        self.assertEqual(before.acquire("x", wait=False), "holder")
        from coop_harness.duo_lock import DuoBusy, holds_duo
        self.assertTrue(old_lock.holds_duo(self.home) and holds_duo(self.home))
        with self.assertRaisesRegex(DuoBusy, "held by old"):
            self.lock(1, "new").acquire("x", wait=False)
        before.release()
        mine = self.lock(1, "new")
        self.assertEqual(mine.acquire("x", wait=False), "holder")
        with self.assertRaises(old_lock.DuoBusy):
            before.acquire("x", wait=False)
        self.assertEqual(self.holders(), ["new", "new"])

    def test_each_pair_has_its_own_games_displays_and_ports(self):
        script = ("import json, sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness import Session\n"
                  "from coop_harness import common, profiling, runner\ns = Session()\n"
                  "print(json.dumps({'games': [[str(g.install), str(g.control), str(g.prefix), str(g.my_games), g.display, "
                  "g.tracy_port, str(s.plugin_log(g.name))] for g in s.games], 'home': str(common.TEST_HOME), "
                  "'profiles': str(profiling.PROFILES), 'traces': str(common.TRACES), 'stop': s.duo_lock().stop_command, "
                  "'history': str(s.history_path())}))")

        def read(pair):
            env = {key: value for key, value in os.environ.items() if key not in ("COOP_DISPLAY", "COOP_PACK", "COOP_CLIENT_USER")}
            done = subprocess.run([sys.executable, "-c", script, str(self.SCRIPTS)], capture_output=True, text=True,
                                  env={**env, "COOP_DUO_PAIR": str(pair), "COOP_DUO_HOME": str(self.home)})
            self.assertEqual(done.returncode, 0, done.stderr)
            return json.loads(done.stdout)

        first, second = read(1), read(2)
        self.assertEqual([game[4:6] for game in first["games"]], [[":99", 8086], [":100", 8087]])
        self.assertEqual([game[4:6] for game in second["games"]], [[":199", 8088], [":200", 8089]])
        self.assertTrue(first["home"].endswith("coop-test"), "pair 1 keeps the folder every checkout had")
        for key in ("home", "profiles", "traces"):
            self.assertNotEqual(first[key], second[key])
        paths = [{value for game in each["games"] for value in game if isinstance(value, str)} for each in (first, second)]
        self.assertFalse(paths[0] & paths[1])
        self.assertEqual(first["history"], second["history"])
        for pair, each in ((1, first), (2, second)):
            self.assertIn(f"COOP_DUO_PAIR={pair}", each["stop"], "a waiter stops the pair the hold was on")

    def test_stopping_one_pair_never_signals_the_others_processes(self):
        from coop_harness.game import Game
        games = {pair: Game("", install=self.home / str(pair), prefix=self.home / str(pair) / "prefix-host") for pair in (1, 2)}
        session = Session()
        self.addCleanup(session.close)
        session.games = (games[2], games[2])
        environs = {100 + pair: f"WINEPREFIX={game.prefix}/pfx".encode() for pair, game in games.items()}
        signalled = []

        def signal_process(pid, sig):
            signalled.append(pid)
            environs.pop(pid, None)
        with patch.object(Session, "process_environs", lambda ctx: dict(environs)), \
                patch.object(Session, "signal_process", lambda ctx, pid, sig: signal_process(pid, sig)):
            session.stop_duo()
        self.assertEqual(signalled, [102])

    def test_a_guest_in_another_pairs_world_fails(self):
        session = Session()
        self.addCleanup(session.close)
        worlds = {"": 7, "client": 7}
        with patch.object(type(session.host), "read_status", lambda game: {"session": {"world": worlds[game.name]}}):
            session.check_same_world()
            worlds["client"] = 8
            with self.assertRaisesRegex(TestFailure, "not in its own host's world"):
                session.check_same_world()
            worlds.update({"": 0, "client": 0})
            with self.assertRaises(TestFailure):
                session.check_same_world()

    def test_a_checkout_chooses_its_pair(self):
        from coop_harness.pairs import checkout_pair
        with patch.dict(os.environ):
            os.environ.pop("COOP_DUO_PAIR", None)
            self.assertEqual(checkout_pair(self.home), 1)
            (self.home / "build/coop-test").mkdir(parents=True)
            (self.home / "build/coop-test/pair").write_text("2\n")
            self.assertEqual(checkout_pair(self.home), 2)
            os.environ["COOP_DUO_PAIR"] = "1"
            self.assertEqual(checkout_pair(self.home), 1)
            os.environ["COOP_DUO_PAIR"] = "3"
            with self.assertRaisesRegex(SystemExit, "no duo pair '3'"):
                checkout_pair(self.home)

    def test_the_second_pair_refuses_a_pack_and_two_accounts(self):
        for extra in ({"COOP_CLIENT_USER": "someone"},):
            done = subprocess.run([sys.executable, "-c", "import coop_harness.common"], cwd=self.SCRIPTS, capture_output=True,
                                  text=True, env={**os.environ, "COOP_DUO_PAIR": "2", **extra})
            self.assertIn("use pair 1", done.stderr)
            self.assertNotEqual(done.returncode, 0)

    def test_the_reminder_and_the_nudge_know_both_pairs(self):
        from coop_harness.duo_lock import DuoBusy
        sys.path.insert(0, str(self.SCRIPTS))
        import duo_hook
        import duo_nudge
        for pair, name in ((1, "a"), (2, "b")):
            self.lock(pair, name).acquire("repro session", capped=True)
            with self.assertRaises(DuoBusy):
                self.lock(pair, "w").acquire("x", wait=False, keep_place=True)
        self.assertIn("shared duo pair 2", duo_hook.warning("/wt/b", self.home, {"tool_name": "Read"}))
        self.assertIn("shared duo (", duo_hook.warning("/wt/a", self.home, {"tool_name": "Read"}))
        later = time.time() + 5 * 60
        found = [duo_nudge.nudge(self.home, now=later, pair=pair) for pair in (1, 2)]
        self.assertEqual([worker for worker, _ in found], ["a", "b"])
        self.assertIn("duo pair 2", found[1][1])
        self.assertEqual([duo_nudge.nudge(self.home, now=later + 60, pair=pair) for pair in (1, 2)], [None, None])


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class WindowsHold(unittest.TestCase):
    """Windows has no queue: the process that claimed the duo owns it, and another session can't drive or stop it."""

    def setUp(self):
        import psutil
        from coop_harness import game as game_module
        from coop_harness.actions import repro
        self.repro, self.game_module = repro, game_module
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        self.session = Session()  # before WINDOWS: a Game finds Documents through Windows' API
        self.addCleanup(self.session.close)
        for patcher in (patch.dict(os.environ, {"COOP_DUO_HOME": str(self.home)}), patch.object(repro, "WINDOWS", True),
                        patch.object(game_module, "WINDOWS", True), patch.object(game_module, "FRONTS", set())):
            patcher.start()
            self.addCleanup(patcher.stop)
        os.environ.pop(game_module.FREE_ENV, None)
        # Another MCP session: a live process this one does not descend from.
        self.other = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
        self.addCleanup(self.other.wait)
        self.addCleanup(self.other.kill)
        self.other_created = psutil.Process(self.other.pid).create_time()

    def held_by_other(self):
        (self.home / self.repro.WINDOWS_HOLD).write_text(json.dumps(
            {"pid": self.other.pid, "created": self.other_created, "what": "repro session in QASmoke"}))

    def test_another_sessions_duo_cannot_be_attached_driven_or_stopped(self):
        self.held_by_other()
        with self.assertRaisesRegex(TestFailure, f"held by process {self.other.pid}"):
            self.session.duo_claim("repro-mcp", "repro session in Riverwood")
        with self.assertRaisesRegex(TestFailure, "input: not ours"):
            self.game_module.check_duo_held({"cmd": "input"})
        self.game_module.check_duo_held({"cmd": "status"})  # reads stay open, as on Linux
        with patch.object(Session, "stop_duo") as stop, self.assertRaisesRegex(TestFailure, "duo_stop: not ours"):
            self.session.duo_free("repro-mcp", "done")
        stop.assert_not_called()

    def test_its_own_hold_drives_and_stops_and_a_dead_holder_holds_nothing(self):
        self.assertEqual(self.session.duo_claim("repro-mcp", "repro session"), "holder")
        self.assertEqual(self.session.duo_claim("repro-mcp", "again"), "holder")
        self.game_module.check_duo_held({"cmd": "input"})
        with patch.object(Session, "stop_duo") as stop:
            self.assertEqual(self.session.duo_free("repro-mcp", "done"), "freed")
        stop.assert_called_once()
        self.assertFalse((self.home / self.repro.WINDOWS_HOLD).exists())
        self.held_by_other()
        self.other.kill()
        self.other.wait()
        self.assertEqual(self.session.duo_claim("repro-mcp", "after"), "holder")


class DuoHookTests(unittest.TestCase):
    """scripts/duo_hook.py: a session holding the duo while others wait is told to free it when it works offline."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import duo_hook
        self.hook = duo_hook

    def lock(self, worktree, name):
        from coop_harness.duo_lock import DuoLock
        lock = DuoLock(self.home, worktree, name, out=io.StringIO())
        self.addCleanup(lock.release)
        return lock

    def held(self, waiting=True):
        from coop_harness.duo_lock import DuoBusy
        self.assertEqual(self.lock("/wt/a", "a").acquire("repro session in Riverwood", capped=True), "holder")
        if waiting:
            with self.assertRaises(DuoBusy):
                self.lock("/wt/b", "b").acquire("x", wait=False, keep_place=True)

    def warn(self, tool, root="/wt/a", **arguments):
        return self.hook.warning(root, self.home, {"tool_name": tool, "tool_input": arguments})

    def test_reading_code_while_holding_with_others_waiting_is_warned(self):
        self.held()
        for tool in ("mcp__ida-multi-mcp__decompile", "Read", "Edit"):
            message = self.warn(tool)
            self.assertIn("You hold the shared duo", message)
            self.assertIn("1 waiting", message)
            self.assertIn("the 15-minute cap", message)
        self.assertIn("Free it", self.warn("Bash", command="scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin"))

    def test_no_warning_while_driving_the_games_alone_or_for_another_checkout(self):
        self.held()
        self.assertIsNone(self.warn("mcp__skyrim-coop__trace_read"))
        self.assertIsNone(self.warn("Bash", command="python3 scripts/coop_test.py stop"))
        self.assertIsNone(self.warn("Read", root="/wt/b"))

    def test_no_warning_with_nobody_waiting(self):
        self.held(waiting=False)
        self.assertIsNone(self.warn("Read"))

    def test_one_reminder_every_two_minutes_per_session(self):
        root = self.home / "checkout"
        (root / "build").mkdir(parents=True)
        self.assertTrue(self.hook.due(root, "s1", now=1000))
        self.assertFalse(self.hook.due(root, "s1", now=1100))
        self.assertTrue(self.hook.due(root, "s2", now=1100))
        self.assertTrue(self.hook.due(root, "s1", now=1121))


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class DuoNudgeTests(unittest.TestCase):
    """scripts/duo_nudge.py: an idle interactive hold with someone waiting gets its worker told to free it."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import duo_nudge
        self.nudge = duo_nudge.nudge

    def lock(self, worktree, name):
        from coop_harness.duo_lock import DuoLock
        lock = DuoLock(self.home, worktree, name, out=io.StringIO())
        self.addCleanup(lock.release)
        return lock

    def held(self, capped=True, waiting=True):
        from coop_harness.duo_lock import DuoBusy
        self.assertEqual(self.lock("/wt/a", "a").acquire("repro", capped=capped), "holder")
        if waiting:
            with self.assertRaises(DuoBusy):
                self.lock("/wt/b", "b").acquire("x", wait=False, keep_place=True)
        return time.time()

    def test_an_idle_hold_with_a_waiter_is_nudged_once_every_ten_minutes(self):
        start = self.held()
        self.assertIsNone(self.nudge(self.home, now=start + 60))
        worker, message = self.nudge(self.home, now=start + 5 * 60)
        self.assertEqual(worker, "a")
        self.assertIn("1 waiting (b)", message)
        self.assertIn("duo_stop", message)
        self.assertIsNone(self.nudge(self.home, now=start + 9 * 60))
        self.assertIsNotNone(self.nudge(self.home, now=start + 16 * 60))

    def test_no_nudge_with_nobody_waiting(self):
        start = self.held(waiting=False)
        self.assertIsNone(self.nudge(self.home, now=start + 5 * 60))

    def test_a_batch_hold_is_never_nudged(self):
        start = self.held(capped=False)
        self.assertIsNone(self.nudge(self.home, now=start + 30 * 60))

    def test_a_keepers_hold_running_a_batch_is_not_nudged(self):
        """duo --keep-running, then a scenario run: the scenario drives the games, so the hold is not idle."""
        start = self.held(capped=False)
        holder = self.lock("/wt/a", "a")
        with holder._state() as state:
            state["holder"]["keeper"] = True
        play = self.lock("/wt/a", "a")  # an unmarked join (play --attach) still leaves it idle
        self.assertEqual(play.acquire("play --attach", wait=False), "joined")
        self.assertIsNotNone(self.nudge(self.home, now=start + 30 * 60))
        (self.home / "nudged.json").unlink()
        self.assertEqual(holder.acquire("scenario", wait=False, batch=True), "joined")
        self.assertIsNone(self.nudge(self.home, now=start + 30 * 60))
        holder.release()
        self.assertIsNotNone(self.nudge(self.home, now=start + 30 * 60))


class ClipLoads(unittest.TestCase):
    def setUp(self):
        self.ctx = MagicMock()
        self.ctx.CLIP_LOADS_HELD = set()
        self.ctx.failure = TestFailure

    def test_clip_release_precedes_cleanup_that_can_fail(self):
        from coop_harness.actions.repro import ReproActions
        self.ctx.CLIP_LOADS_HELD = {"client"}
        self.ctx.voice_unwatch.side_effect = TestFailure("observer unavailable")
        with self.assertRaisesRegex(TestFailure, "observer unavailable"):
            ReproActions.unstage(self.ctx)
        self.ctx.hold_clip_loads.assert_called_once_with("client", False)

    def test_missed_replies_leave_the_hold_for_unstage(self):
        from coop_harness.actions.repro import ReproActions
        self.ctx.player_command.side_effect = [TestFailure("timeout"), {"held": True}, {"held": False}]
        with self.assertRaisesRegex(TestFailure, "timeout"):
            ActorsActions.hold_clip_loads(self.ctx, "client")
        with self.assertRaisesRegex(TestFailure, "did not confirm"):
            ActorsActions.hold_clip_loads(self.ctx, "client", False)
        self.assertEqual(self.ctx.CLIP_LOADS_HELD, {"client"})
        self.ctx.hold_clip_loads.side_effect = lambda *args: ActorsActions.hold_clip_loads(self.ctx, *args)
        self.ctx.staged.return_value = []
        self.ctx.LINE_DELAY = 40
        ReproActions.unstage(self.ctx)
        self.assertFalse(self.ctx.CLIP_LOADS_HELD)
        self.assertEqual(self.ctx.LINE_DELAY, 0)
        ReproActions.unstage(self.ctx)
        self.ctx.hold_clip_loads.assert_called_once_with("client", False)
        self.ctx.line_delay.assert_called_once_with(0)
        self.assertEqual([sent.args for sent in self.ctx.player_command.call_args_list], [
            ("client", {"cmd": "clip_loads", "hold": held}) for held in (True, False, False)
        ])

    def test_town_idles_wait_for_the_copies_to_catch_up_and_fail_on_a_lasting_difference(self):
        from coop_harness.actions import clip_loads
        for lasting in (False, True):
            with self.subTest(lasting=lasting):
                ctx = Session()
                self.addCleanup(ctx.close)
                ctx.check_for_crash = Mock()
                ctx.expect_instant_callbacks_held = Mock()
                hod = "Hod state.sit_sleep: host (owner) 3 vs client copy 0"
                ctx.check_desync = Mock(side_effect=lambda known: [hod] if lasting or ctx.check_desync.call_count < 3 else [])
                with patch.object(clip_loads, "CATCH_UP_SECONDS", 0.5):
                    if lasting:
                        with self.assertRaisesRegex(TestFailure, "copies catch up with their owners.*Hod"):
                            clip_loads.HeldClips(ctx).expect_idles_load(seconds=45)
                    else:
                        clip_loads.HeldClips(ctx).expect_idles_load(seconds=45)
                        self.assertEqual(ctx.check_desync.call_count, 3)
                ctx.expect_instant_callbacks_held.assert_called_once_with("client", seconds=45)

    def test_clip_scenarios_try_to_release_on_failure_and_keep_an_unconfirmed_release_for_retry(self):
        for name, observation in (("copy_deleted_while_clips_load", "copy_goes_while_turn_loads"),
                                  ("instant_clip_load_replaced", "expect_instant_callbacks_held")):
            with self.subTest(scenario=name):
                ctx = Session()
                self.addCleanup(ctx.close)
                ctx.scene = Mock()
                ctx.freeze_world = Mock()
                ctx.player_command = Mock(side_effect=[{"held": True}, TestFailure("lost release"), {"held": False}])
                setattr(ctx, observation, Mock(side_effect=TestFailure("observation failed")))
                with self.assertRaisesRegex(TestFailure, "observation failed"):
                    ctx.registry.launches[name].run(ctx)  # the second is a round of the first
                self.assertEqual([sent.args for sent in ctx.player_command.call_args_list], [
                    ("client", {"cmd": "clip_loads", "hold": True}),
                    ("client", {"cmd": "clip_loads", "hold": False}),
                ])
                self.assertEqual(ctx.CLIP_LOADS_HELD, {"client"})
                ctx.unstage()
                self.assertEqual(ctx.player_command.call_count, 3)
                ctx.player_command.assert_called_with("client", {"cmd": "clip_loads", "hold": False})
                self.assertFalse(ctx.CLIP_LOADS_HELD)

    def test_deletion_must_keep_the_same_copy_reader(self):
        ctx = self.ctx
        ctx.spawn_host_npc.return_value = (15, 3, 42)
        ctx.graph_stream.return_value = {"actors": [{"form": 15, "role": "owner"}]}
        ctx.host_npc_state.return_value = ctx.local_player.return_value = {"position": [1, 2, 3]}
        ctx.game.return_value.rpc.side_effect = [None, {"ok": True, "deleted": True, "has_3d": False}]
        ctx.wait_for.side_effect = lambda label, read, timeout: read() or read()
        turn = dict(live=True, kind=47, copy=42, reader=7, owner_gone=False, callback_held=True)
        other = dict(turn, copy=43, reader=8)
        ctx.queued_clip_loads.side_effect = [[dict(turn, reader=1)], [], [other], [other, turn], [other, dict(turn, reader=9)]]
        with self.assertRaisesRegex(TestFailure, "lost its queued turn reader"):
            ActorsActions.copy_goes_while_turn_loads(ctx)
        ctx.remove_host_npc.assert_called_once_with(15)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)
        self.assertEqual([call.args for call in ctx.hold_clip_loads.call_args_list], [("client", False), ("client",)])

    def test_instant_loads_need_proof_of_the_callback(self):
        for held, message in ((False, "lost a queued"), (None, "could not identify")):
            self.ctx.queued_clip_loads.return_value = [dict(live=True, kind=4, owner=7, callback_held=held)]
            with self.assertRaisesRegex(TestFailure, message):
                ActorsActions.expect_instant_callbacks_held(self.ctx, "client")

    def test_only_private_readers_count_and_release_waits_for_the_queue(self):
        ctx = self.ctx
        ambient = dict(live=True, kind=4, owner=21, callback_held=True)
        first = dict(ambient, owner=0, copy=30, reader=7)
        second = dict(first, reader=8)
        ctx.queued_clip_loads.side_effect = [[ambient, first], [first, second], [second], []]
        ctx.game_frame.side_effect = [0, 15, 30, 45]
        ctx.wait_for.side_effect = lambda label, read, timeout: read() or read()
        result = ActorsActions.expect_instant_callbacks_held(ctx, "client", seconds=0)
        self.assertEqual(result, {"instant_loads": 2})
        self.assertEqual(ctx.queued_clip_loads.call_count, 4)
        ctx.hold_clip_loads.assert_called_once_with(instance="client", held=False)


class WhoWakes(unittest.TestCase):
    def watch(self, poll_fails=False, stop_fails=False):
        ctx = MagicMock()
        ctx.resolve.side_effect = lambda ref, instance: ref
        def command(instance, request):
            if request.get("stop") and stop_fails:
                raise TestFailure("stop refused")
            if "refs" not in request and not request.get("stop") and poll_fails:
                raise TestFailure("poll timed out")
            return {"events": [], "dropped": 0, "disabled_hooks": ""}
        ctx.player_command.side_effect = command
        return ctx

    def stops(self, ctx):
        return [call.args[1] for call in ctx.player_command.call_args_list if call.args[1].get("stop")]

    def test_frame_observations_do_not_claim_zero_native_calls(self):
        ctx = self.watch()
        ctx.player_command.side_effect = [
            {"events": [], "callers_available": False},
            {"events": [{"ref": 42, "what": "woke"}, {"ref": 42, "what": "slept"}]},
        ]
        result = PhysicsActions.who_wakes(ctx, "", [42], seconds=0)
        self.assertEqual(result["woke"], {"2A": 1})
        self.assertEqual(result["slept"], {"2A": 1})
        for field in ("calls", "callers", "through"):
            self.assertIsNone(result[field])
        self.assertIn("60849", result["callers_error"])
        self.assertIn("61525", result["callers_error"])

    def test_an_idle_native_watch_can_report_zero_calls(self):
        ctx = self.watch()
        ctx.player_command.side_effect = [{"events": [], "callers_available": True}, {"events": []}]
        result = PhysicsActions.who_wakes(ctx, "", [42], seconds=0)
        self.assertEqual((result["calls"], result["callers"], result["through"]), (0, [], {}))
        self.assertNotIn("callers_error", result)

    def test_native_watch_keeps_stacks_and_the_triggering_body_across_drains(self):
        ctx = self.watch()
        activate = {"ref": 42, "what": "activate", "stack": ["a"]}
        island = {"ref": 42, "what": "mark_island", "stack": ["b", "a"],
                  "through": {"ref": 20, "base": 12, "motion": 4}}
        ctx.player_command.side_effect = [
            {"events": [activate], "dropped": 2, "callers_available": True, "disabled_hooks": "one,two"},
            {"events": [island, {"ref": 42, "what": "woke"}], "dropped": 3},
            {"events": [activate, {"ref": 42, "what": "slept"}], "dropped": 1},
        ]
        with patch("coop_harness.actions.physics.time.monotonic", side_effect=[0, 0, 1]), \
             patch("coop_harness.actions.physics.time.sleep"):
            result = PhysicsActions.who_wakes(ctx, "", [42], seconds=1)
        self.assertEqual([call.args for call in ctx.player_command.call_args_list], [
            ("", {"cmd": "activate_watch", "refs": [42]}),
            ("", {"cmd": "activate_watch"}),
            ("", {"cmd": "activate_watch", "stop": True}),
        ])
        self.assertEqual(result["calls"], 3)
        self.assertEqual(result["woke"], {"2A": 1})
        self.assertEqual(result["slept"], {"2A": 1})
        self.assertEqual(result["through"], {"14 (base C, motion 4)": 1})
        self.assertEqual(result["callers"], [
            {"what": "activate", "count": 2, "stack": "a"},
            {"what": "mark_island", "count": 1, "stack": "b < a"},
        ])
        self.assertEqual(result["dropped"], 6)
        self.assertEqual(result["hooks_left_out"], 2)

    def test_a_missed_start_reply_still_stops_the_watch(self):
        ctx = self.watch()
        ctx.player_command.side_effect = [TestFailure("start timed out"), TestFailure("stop refused")]
        with self.assertRaisesRegex(TestFailure, "start timed out"):
            PhysicsActions.who_wakes(ctx, "", [42], seconds=0)
        self.assertEqual(len(self.stops(ctx)), 1)

    def test_a_failed_poll_still_stops_the_watch_and_keeps_its_error(self):
        ctx = self.watch(poll_fails=True)
        with patch("coop_harness.actions.physics.time.sleep"), self.assertRaisesRegex(TestFailure, "poll timed out"):
            PhysicsActions.who_wakes(ctx, "", [0x33288], seconds=5)
        self.assertEqual(len(self.stops(ctx)), 1)

    def test_a_failed_stop_never_hides_the_first_error(self):
        ctx = self.watch(poll_fails=True, stop_fails=True)
        with patch("coop_harness.actions.physics.time.sleep"), self.assertRaisesRegex(TestFailure, "poll timed out"):
            PhysicsActions.who_wakes(ctx, "", [0x33288], seconds=5)

    def test_a_failed_stop_after_a_clean_watch_is_reported(self):
        ctx = self.watch(stop_fails=True)
        with patch("coop_harness.actions.physics.time.sleep"), self.assertRaisesRegex(TestFailure, "stop refused"):
            PhysicsActions.who_wakes(ctx, "", [0x33288], seconds=0)


class KillMoveActions(unittest.TestCase):
    def test_bare_hands_clear_a_spell_and_a_weapon_from_their_own_hands(self):
        ctx = MagicMock()
        hands = [{"state": {"hands": [0x12FCD, 0x12EB7]}}, {"state": {"hands": [0, 0]}}]
        ctx.player_snapshot.side_effect = lambda instance: hands.pop(0) if len(hands) > 1 else hands[0]
        ctx.game.return_value.rpc.return_value = {"ok": True}
        CombatActions.equip_weapon(ctx, "", 0)
        ctx.game.return_value.rpc.assert_called_once_with({"cmd": "lower_hands"})
        predicate = ctx.wait_for.call_args.args[1]
        self.assertTrue(predicate())
        hands[0] = {"state": {}}
        self.assertFalse(predicate())

    def test_bare_hands_need_a_hands_readout(self):
        ctx = MagicMock()
        ctx.player_snapshot.return_value = {}
        ctx.failure.side_effect = TestFailure
        with self.assertRaises(TestFailure):
            CombatActions.equip_weapon(ctx, "", 0)
        ctx.game.return_value.rpc.assert_not_called()


class KillMoveTableTests(unittest.TestCase):
    """The kill move table and the measures kill_move_on takes per kill move (docs/re/systems/kill-moves.md)."""

    @staticmethod
    def trace(offsets, blow="KillActor"):
        """Two games' pairs: each game's attacker at the origin, the victim at `offsets[game]` (gap, height) from it,
        from that game's own kill move start, its `blow` event at 1.5 s; the client's clip starts 0.3 s later (a copy's lag)."""
        from coop_harness.objects import AnimTrace
        trace = AnimTrace.__new__(AnimTrace)
        trace.entries, trace.session = [], MagicMock()
        for game, start in (("", 10.0), ("client", 10.3)):
            trace.entries.append({"game": game, "who": "attacker", "kind": "state", "time": start, "state": {"kill_move": True}})
            for step in range(20):
                t = start + step * 0.1
                gap, height = offsets[game](step * 0.1)
                trace.entries.append({"game": game, "who": "attacker", "kind": "pos", "time": t, "pos": [0, 0, 0], "yaw": 0.0})
                trace.entries.append({"game": game, "who": "victim", "kind": "pos", "time": t, "pos": [0, gap, height], "yaw": 3.14})
            trace.entries.append({"game": game, "who": "victim", "kind": "graph", "event": blow, "time": start + 1.5})
        return trace

    def test_a_copy_behind_its_owner_by_its_lag_shows_the_pair_alike(self):
        from coop_harness.actions.combat import kill_move_apart
        same = lambda t: (60.0, 0.0)
        apart = kill_move_apart(self.trace({"": same, "client": same}), "", "client")
        self.assertEqual((apart["gap"], apart["height"], apart["turn"]), (0.0, 0.0, 0.0))

    def test_a_victim_shown_higher_on_the_other_game_is_measured_before_the_blow_only(self):
        from coop_harness.actions.combat import kill_move_apart
        # Above by 30 until the blow (1.5 s), by 90 after it: the ragdoll's fall is not the pair's.
        higher = lambda t: (60.0, 30.0 if t < 1.55 else 90.0)
        apart = kill_move_apart(self.trace({"": lambda t: (60.0, 0.0), "client": higher}), "", "client")
        self.assertEqual(apart["height"], 30.0)

    def test_a_clip_without_killactor_is_measured_to_its_killmoveend(self):
        from coop_harness.actions.combat import kill_move_apart
        # Vanilla pa_KillMove2HMSlash: no KillActor, the kill at KillMoveEnd (kill-moves.md); its fall is not the pair's.
        higher = lambda t: (60.0, 0.0 if t < 1.55 else 50.0)
        apart = kill_move_apart(self.trace({"": lambda t: (60.0, 0.0), "client": higher}, blow="KillMoveEnd"), "", "client")
        self.assertEqual(apart["height"], 0.0)

    def test_the_table_has_each_weapons_kill_moves_on_a_person(self):
        from coop_harness.actions.combat import KILL_MOVE_TABLE, KILL_MOVE_WEAPONS
        rows = {(row["victim"], row["weapon"], row["behind"], bool(row["perks"])): row["events"] for row in KILL_MOVE_TABLE}
        self.assertIn("pa_KillMove2HWChopKick", rows[("bandit", "battleaxe", False, False)])
        self.assertEqual(rows[("bandit", "sword", True, False)], ["pa_KillMove1HMBackStab"])
        self.assertIn("pa_KillMove2HWDraugrA", rows[("draugr", "battleaxe", False, False)])
        self.assertNotIn(("bandit", "mace", True, False), rows)  # pa_KillingBlow: no kill move (kill-moves.md)
        self.assertTrue(all(row["weapon"] in KILL_MOVE_WEAPONS or row["weapon"] == "dual swords" for row in KILL_MOVE_TABLE))


class LevelWithVictimTests(unittest.TestCase):
    """20261218-092042: every sabre cat swing left from on the cat's head, the kill move roots' GetTargetHeight refused."""

    def test_a_player_on_the_cats_head_is_not_level(self):
        for height in (-59.0, -88.0, -38.0):
            self.assertEqual(combat.level_with_victim(height), [f"the attacker stands {abs(height):.0f} above its victim, outside 35"])

    def test_level_paired_swings_pass(self):
        for height in (0.0, -0.4, 1.0, 35.0, -35.0):
            self.assertEqual(combat.level_with_victim(height), [])

    def test_an_unread_height_is_named(self):
        self.assertEqual(combat.level_with_victim(None), ["no height read"])


class AttackTakenTests(unittest.TestCase):
    """kill-moves-every 20261218-092042, swing 093907: a press refused while landing, the held press taken 2.1 s later."""

    def test_the_window_opens_at_the_swing_the_game_took(self):
        from coop_harness.checks.combat import attack_taken
        entry = lambda t, event, taken, who="attacker", game="client": {
            "game": game, "who": who, "kind": "input", "event": event, "taken": taken, "time": t}
        entries = [entry(47.909, "attackPowerStartInPlace", False), entry(47.94, "JumpLand", True),
                   entry(48.0, "attackStart", True, who="victim"), entry(48.1, "attackStart", True, game=""),
                   entry(50.047, "attackPowerStartInPlace", True), entry(50.673, "pa_KillMoveSabreCatShortA", True)]
        self.assertEqual(attack_taken(entries, "client")["time"], 50.047)
        self.assertIsNone(attack_taken(entries[:4], "client"))

    def test_a_kill_move_picked_at_the_swing_is_its_own_taken_swing(self):
        from coop_harness.checks.combat import attack_taken
        entries = [{"game": "", "who": "attacker", "kind": "input", "event": "pa_KillMoveBearA", "taken": True, "time": 1.0}]
        self.assertEqual(attack_taken(entries, "")["event"], "pa_KillMoveBearA")


class SkippedClipTests(unittest.TestCase):
    def trace(self, *states):
        return [{"kind": "clips", "game": "client", "who": "lucan", "detail": {name: state}} for name, state in states]

    def test_a_clip_that_ends_without_its_file_is_named(self):
        trace = self.trace(("Enter", {"loaded": False, "at_end": False}), ("Enter", {"loaded": False, "at_end": True}),
                           ("Idle", {"loaded": True, "at_end": False}))
        self.assertEqual(dialogue.skipped_clips(trace), ["[client] lucan: Enter"])

    def test_a_clip_whose_file_arrives_in_time_is_not(self):
        trace = self.trace(("Enter", {"loaded": False, "at_end": False}), ("Enter", {"loaded": True, "at_end": True}))
        self.assertEqual(dialogue.skipped_clips(trace), [])


class ClipMismatchTests(unittest.TestCase):
    def trace(self, *rows):
        return [{"kind": "clips", "game": game, "who": "lucan", "time": at, "clips": list(clips),
                                         "detail": {c: {"local_time": t, "duration": 3.0} for c, t in clips.items()}}
                                        for at, game, clips in rows]

    def test_only_observed_idle_and_gesture_starts_count(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (2.0, "", {"IdleHDLeftAngry": 0.0}),
                           (3.0, "", {"DialogueNeutral": 0.0}))
        trace[1:1] = [dict(kind="action", game="", who="lucan", event=event, time=1.0)
                      for event in ("IdleStopInstant", "moveStart", "IdleHDLeftAngry")]
        self.assertEqual(dialogue.clip_starts(trace, "", "lucan"), [(2.0, "IdleHDLeftAngry"), (3.0, "DialogueNeutral")])

    def test_the_same_clip_a_moment_later_matches(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (0.1, "client", {"Idle": 1.0}), (5.0, "", {"Arms": 0.0}),
                           (5.3, "client", {"Arms": 0.0}), (9.0, "", {"Idle": 1.5}), (9.0, "client", {"Idle": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace), ([], 0))

    def test_an_action_playing_another_clip_is_named_on_both_sides(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (0.0, "client", {"Idle": 1.0}), (2.0, "", {"NPC_TurnLeft180": 0.0}),
                           (2.2, "client", {"NPC_TurnLeft90": 0.0}), (9.0, "", {"Idle": 1.5}), (9.0, "client", {"Idle": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace)[0], ["lucan host NPC_TurnLeft180 at 2.0s", "lucan guest NPC_TurnLeft90 at 2.2s"])

    def test_the_counter_loop_running_on_its_own_clock_is_named(self):
        arms = "AnimObjectCounterRightToArm"
        trace = self.trace((0.0, "", {"Loop": 1.0}), (0.0, "client", {"Loop": 1.0}), (7.3, "client", {arms: 0.0}),
                           (26.7, "", {arms: 0.0}), (40.0, "", {"Loop": 1.5}), (40.0, "client", {"Loop": 1.5}))
        self.assertEqual(sorted(dialogue.clip_mismatches(trace)[0]), [f"lucan guest {arms} at 7.3s", f"lucan host {arms} at 26.7s"])

    def test_a_final_gesture_is_compared_once_watched_past_it(self):
        rows = [(0.0, "", {"Idle": 1.0}), (0.1, "client", {"Idle": 1.0}), (2.0, "", {"ExpressiveE": 0.0}), (2.3, "client", {"ExpressiveH": 0.0})]
        trace = self.trace(*rows)
        self.assertEqual(dialogue.clip_mismatches(trace)[0], [])
        for game in ("", "client"):  # places, each frame, no clip changing
            trace.append({"kind": "pos", "game": game, "who": "lucan", "time": 5.0})
        self.assertEqual(dialogue.clip_mismatches(trace)[0], ["lucan host ExpressiveE at 1.9s", "lucan guest ExpressiveH at 2.2s"])

    def test_a_trace_stopped_before_its_last_clip_is_compared_fails(self):
        from coop_harness.checks.counter import watched_through
        entries = self.trace((0.0, "", {"Idle": 1.0}), (0.1, "client", {"Idle": 1.0}))
        row = dict(games=["", "client"], entries=entries)
        self.assertEqual(len(watched_through(row, 3.0)), 2)
        for game in row["games"]:
            entries.append(dict(kind="pos", game=game, time=3.0))
        self.assertFalse(watched_through(row, 3.0))

    def test_clips_before_since_are_not_compared(self):
        trace = self.trace((0.0, "", {"Loop": 1.0}), (0.0, "client", {"Loop": 1.0}), (2.0, "client", {"Loop": 1.2, "Early": 0.0}),
                           (9.0, "", {"Loop": 1.5}), (9.0, "client", {"Loop": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace, since=5.0), ([], 0))

    def test_blended_clips_are_counted_not_compared(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (0.0, "client", {"Idle": 1.0}), (2.0, "", {"Idle": 1.5, "MT_WalkForwardLeft": 0.0}),
                           (9.0, "", {"Idle": 1.5}), (9.0, "client", {"Idle": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace), ([], 1))

    def test_a_clip_cut_short_and_begun_again_is_a_start_a_loop_is_not(self):
        trace = self.trace((0.0, "", {"Turn": 1.0, "Idle": 2.9}), (0.5, "", {"Turn": 0.02, "Idle": 0.4}))
        self.assertEqual(dialogue.clip_starts(trace, "", "lucan"), [(0.5, "Turn")])

    def test_a_restart_between_samples_shows_in_its_start_time(self):
        # Skyrim: 0.02 at both samples, 0.58 s apart: the host's MT_IdleHHDRightEnter begun again by a moveStop.
        trace = self.trace((11.24, "", {"Enter": 0.02}), (11.82, "", {"Enter": 0.02}))
        self.assertEqual(dialogue.clip_starts(trace, "", "lucan"), [(11.82, "Enter")])


class GraphApartTests(unittest.TestCase):
    """The live comparison (comparisons.GraphApart): only what stays apart from the owner's state now counts."""

    @staticmethod
    def apart():
        from coop_harness.comparisons import GraphApart
        return GraphApart(lasting=2.0)

    def test_an_owner_that_moved_on_is_read_where_it_is_now(self):
        # Skyrim, 2026-11-06: the action's snapshot said 44 s apart; live, the two agree once the transition ends.
        apart = self.apart()
        apart.observe(1, {"Idle", "Leaving"}, {"Idle"}, 10.0)
        apart.observe(1, {"Idle"}, {"Idle"}, 10.3)
        self.assertEqual(apart.finish(60.0), [])
        self.assertEqual(apart.samples, 2)

    def test_a_copy_really_apart_counts_once_with_its_sides(self):
        # Sigrid 13483: the owner dropped the idle, her copy plays it.
        apart = self.apart()
        for now in (10.0, 11.0, 12.0, 13.9):
            apart.observe(2, {"Default"}, {"Default", "IdlePickup_Ground"}, now)
        apart.observe(2, {"Default"}, {"Default"}, 14.0)
        self.assertEqual(apart.finish(20.0), [{"actor": 2, "at": 10.0, "seconds": 4.0, "owner_only": [], "copy_only": ["IdlePickup_Ground"]}])

    def test_a_copy_following_a_moment_late_does_not_count(self):
        apart = self.apart()
        apart.observe(3, {"Walk"}, {"Idle"}, 10.0)
        apart.observe(3, {"Walk"}, {"Walk"}, 11.9)
        self.assertEqual(apart.finish(20.0), [])

    def test_a_graph_not_read_is_no_evidence(self):
        apart = self.apart()
        apart.observe(4, {"Walk"}, {"Idle"}, 10.0)
        apart.observe(4, None, {"Idle"}, 11.0)
        apart.observe(4, {"Walk"}, {"Idle"}, 12.0)
        self.assertEqual(apart.finish(12.5), [])
        self.assertEqual(apart.samples, 2)

    def test_still_apart_at_the_end_counts(self):
        apart = self.apart()
        apart.observe(5, {"Walk"}, {"Idle"}, 10.0)
        self.assertEqual(apart.finish(13.0)[0]["seconds"], 3.0)

    def test_an_actor_no_longer_read_is_no_evidence(self):
        # Skyrim: the party leaves Riverwood, and the graphs left behind stand still where each game last had them.
        apart = self.apart()
        apart.observe(6, {"Walk"}, {"Idle"}, 10.0)
        apart.observe(7, {"Walk"}, {"Idle"}, 10.0)
        apart.keep_only([7])
        self.assertEqual([run["actor"] for run in apart.finish(13.0)], [7])

    def test_a_long_run_no_longer_read_stands_at_its_last_reading(self):
        apart = self.apart()
        for now in (10.0, 13.0, 16.0):
            apart.observe(8, {"Walk"}, {"Idle"}, now)
        apart.observe(8, None, {"Idle"}, 17.0)
        for now in (20.0, 26.0):
            apart.observe(9, {"Walk"}, {"Idle"}, now)
        apart.keep_only([])
        runs = apart.finish(99.0)
        self.assertEqual([(run["actor"], run["seconds"], run["lost"]) for run in runs], [(8, 6.0, True), (9, 6.0, True)])
        from coop_harness.comparisons import graph_apart_line
        self.assertIn("until no longer read", graph_apart_line(apart, 0.0))

    def test_a_graph_that_stopped_cannot_make_a_run(self):
        # An NPC dies just after the pairs were read: its graph stands still and is read for up to 3 s more.
        apart = self.apart()
        for now in (10.0, 12.0, 13.0):
            apart.observe(1, {"Walk"}, {"Idle"}, now)
        apart.keep_only([])
        self.assertEqual(apart.finish(99.0), [])

    def test_a_newly_loaded_npc_never_takes_a_watched_ones_place(self):
        from coop_harness.comparisons import choose_pairs
        pair = lambda owner: (owner, owner + 100)
        self.assertEqual(choose_pairs([pair(5), pair(6)], (), 1, set()), {5})
        # 1 now sorts first, 5 is still read.
        self.assertEqual(choose_pairs([pair(1), pair(5)], (), 1, {5}), {5})
        # 5 has gone: the place is free.
        self.assertEqual(choose_pairs([pair(1)], (), 1, {5}), {1})
        self.assertEqual(choose_pairs([pair(1), pair(5)], {5}, None, set()), {5})
        self.assertEqual(choose_pairs([pair(1), pair(5)], (), None, set()), {1, 5})

    def test_held_copies_are_not_paired_by_their_empty_session(self):
        from coop_harness.observations import Observations
        ctx = Observations()
        row = lambda role, sid: {"role": role, "player": False, "mod": {"session_id": sid},
                                 "placement": {"has_3d": True}, "state": {"dead": False}}
        class Game:
            def __init__(self, world):
                self.world = world
            def read_status(self):
                return {"world": self.world}
        # A guest's held copy and an unlinked own NPC both read -1, as a real pair (1) goes on.
        host = {"1": row("own", 1), "2": row("own", -1)}
        guest = {"11": row("copy", 1), "12": row("copy", -1)}
        self.assertEqual(ctx.copy_pairs([Game(host), Game(guest)]), {1: (1, 11)})

    def test_only_a_living_npc_in_3d_is_watched(self):
        from coop_harness.observations import Observations
        ctx = Observations()
        row = lambda role, sid, **more: {"role": role, "player": more.pop("player", False), "mod": {"session_id": sid},
                                         "placement": {"has_3d": more.pop("has_3d", True)}, "state": {"dead": more.pop("dead", False)}}
        class Game:
            def __init__(self, world):
                self.world = world
            def read_status(self):
                return {"world": self.world}
        host = {"1": row("own", 1), "2": row("own", 2, dead=True), "3": row("own", 3), "4": row("own", 4, player=True), "5": row("own", 5)}
        guest = {"11": row("copy", 1), "12": row("copy", 2, dead=True), "13": row("copy", 3, has_3d=False), "14": row("copy", 4, player=True)}
        self.assertEqual(ctx.copy_pairs([Game(host), Game(guest)]), {1: (1, 11)})

    def test_the_flow_line_says_what_it_read(self):
        from coop_harness.comparisons import graph_apart_line
        self.assertEqual(graph_apart_line(self.apart(), 0.0), "")
        apart = self.apart()
        apart.observe(0x13483, {"A"}, {"A"}, 1.0)
        self.assertIn("no run of 2 s", graph_apart_line(apart, 0.0))


class ActiveStatesTests(unittest.TestCase):
    """graph_state's reply: an empty graph is a reading, no reply or broken bytes are none."""

    @staticmethod
    def saved(machines=(("m", "s"),), header=8):
        text = lambda value: len(value).to_bytes(2, "little") + value.encode()
        section = len(machines).to_bytes(4, "little")
        for machine, state in machines:
            section += text(machine) + bytes(4) + text(state) + bytes(8)
        return (bytes(header) + text("p") + len(section).to_bytes(4, "little") + section).hex()

    def test_a_graph_reads_as_its_states(self):
        from coop_harness.comparisons import active_states
        self.assertEqual(active_states(self.saved()), {"p/m=s"})
        self.assertEqual(active_states(self.saved(())), set())
        # Non-actor references omit the 8-byte actor flags prefix.
        self.assertEqual(active_states(self.saved((("DweButton01Behavior", "Ready"),), header=0), header=0),
                         {"p/DweButton01Behavior=Ready"})
        # The actor's flags and no graph: a copy whose behaviour graph is not ready is no reading.
        self.assertIsNone(active_states(bytes(8).hex()))
        self.assertIsNone(active_states("", header=0))

    def test_no_reply_or_broken_bytes_is_no_reading(self):
        from coop_harness.comparisons import active_states
        for broken in ("", None, "00", "zz", self.saved()[:-2], self.saved()[:30]):
            self.assertIsNone(active_states(broken), broken)

    def test_a_failed_read_ends_a_run_uncounted(self):
        # The reply's `{"ok": false}` has no state: without this a gap reads as an empty graph, apart.
        from coop_harness.comparisons import GraphApart, active_states
        apart = GraphApart()
        apart.observe(1, {"Idle"}, active_states(""), 11.0)
        apart.observe(1, {"Idle"}, active_states(""), 13.1)
        self.assertEqual(apart.finish(13.2), [])

    def test_a_watch_that_dies_leaves_no_open_run(self):
        from coop_harness.observations import Observations
        states = {"": self.saved((("m", "a"),)), "client": self.saved((("m", "b"),))}
        role = lambda name: {"role": name, "player": False, "mod": {"session_id": 1}, "placement": {"has_3d": True}, "state": {}}

        class Game:
            def __init__(self, name):
                self.name, self.calls = name, 0
                self.rpc_connections = {}
            def read_status(self):
                return {"world": {"1" if not self.name else "2": role("own" if not self.name else "copy")}}
            def rpc(self, request, timeout=3.0):
                self.calls += 1
                if self.calls > 2:
                    raise OSError("the game went away")
                return {"state": states[self.name]}
            def close(self):
                pass
        ctx = Observations()
        games = {"": Game(""), "client": Game("client")}
        ctx.game = lambda name="": games[name]
        watch = ctx.graph_watch_start(every=0.01)
        watch["thread"].join(5)
        self.assertFalse(watch["thread"].is_alive())
        self.assertEqual(watch["apart"].open, {})
        self.assertIn("no run", ctx.graph_watch_stop(watch))


class GraphExpectTests(unittest.TestCase):
    """expect's "graph" check: owner and copy read live; a watch that read too little fails, never passes."""

    def run_expect(self, games, value=None, field=None, seconds=0.6, within=1.0):
        from coop_harness.actions.repro import ReproActions
        from coop_harness.observations import Observations

        class Ctx(ReproActions, Observations):
            REPRO_HANDLES = {"wolf": {"host": 1, "guest": 2}}
            def failure(self, message):
                return AssertionError(message)
        ctx = Ctx()
        ctx.game = lambda name="": games[name]
        return ctx.expect("wolf", "graph", within=within, seconds=seconds, value=value, field=field)

    def games(self, owner_present=True, fail_after=None, replies=None):
        """replies(game name, call number): the rpc's reply, as Game.rpc gives it (None for a lost connection)."""
        state = ActiveStatesTests.saved((("m", "a"),))
        role = lambda name: {"role": name, "player": False, "mod": {"session_id": 1}, "placement": {"has_3d": True}, "state": {}}

        class Game:
            def __init__(self, name):
                self.name, self.calls, self.rpc_connections = name, 0, {}
            def read_status(self):
                if not self.name:
                    return {"world": {"1": role("own")} if owner_present else {}}
                return {"world": {"2": role("copy")}}
            def rpc(self, request, timeout=3.0):
                self.calls += 1
                if fail_after is not None and self.calls > fail_after:
                    raise OSError("the game went away")
                return replies(self.name, self.calls) if replies else {"state": state}
            def close(self):
                pass
        return {"": Game(""), "client": Game("client")}

    def test_agreeing_graphs_read_throughout_pass(self):
        self.assertGreater(self.run_expect(self.games())["samples"], 0)

    def test_a_pair_never_read_fails(self):
        with self.assertRaisesRegex(AssertionError, "read 0 times"):
            self.run_expect(self.games(owner_present=False))

    def test_a_watch_that_dies_fails(self):
        with self.assertRaisesRegex(AssertionError, "graph watch stopped"):
            self.run_expect(self.games(fail_after=1))

    def test_a_quiet_owner_fails_when_changes_are_asked_for(self):
        """120 uneventful seconds prove nothing about following: `value` asks for that many owner graph changes."""
        with self.assertRaisesRegex(AssertionError, "changed 0 times, fewer than 3"):
            self.run_expect(self.games(), value=3)

    def test_replies_that_are_no_reading_never_pass(self):
        """Game.rpc gives None on a lost connection; an error reply or broken bytes are no reading either."""
        for reply in (None, {"ok": False, "error": "no graph"}, {"state": "zz"}, {"state": bytes(8).hex()}):
            with self.subTest(reply=reply), self.assertRaisesRegex(AssertionError, "both read 0 times"):
                self.run_expect(self.games(replies=lambda name, call, reply=reply: reply))

    def test_missing_readings_are_no_owner_changes(self):
        """Codex on PR #38: one unchanged graph between missing replies counted 7 changes and passed value=3."""
        state = ActiveStatesTests.saved((("m", "a"),))
        replies = lambda name, call: {"state": state} if call % 2 else None
        with self.assertRaisesRegex(AssertionError, "changed 0 times|read .* times"):
            self.run_expect(self.games(replies=replies), value=3, seconds=1.5, within=2.0)

    def test_a_gap_in_readings_as_long_as_a_run_fails(self):
        state = ActiveStatesTests.saved((("m", "a"),))
        replies = lambda name, call: None if 3 <= call <= 8 else {"state": state}
        with self.assertRaisesRegex(AssertionError, "without a reading of both"):
            self.run_expect(self.games(replies=replies), seconds=3.0, within=1.0)

    def test_missing_readings_never_end_a_run_apart(self):
        """Codex on PR #38: a copy apart all along, with every third reply missing, passed: each gap ended the run."""
        turn, idle = ActiveStatesTests.saved((("m", "CannedTurnState"),)), ActiveStatesTests.saved((("m", "Idle"),))
        wrong = ActiveStatesTests.saved((("m", "LoopingTurnRight"),))

        def replies(name, call):
            if call % 3 == 0:
                return None
            return {"state": (turn if call % 2 else idle) if not name else wrong}
        with self.assertRaisesRegex(AssertionError, "apart for 1 s or more"):
            self.run_expect(self.games(replies=replies), field="CannedTurnState", value=1, seconds=3.2, within=1.0)

    def test_the_owner_must_enter_the_named_state(self):
        """A wolf scenario passes only on the canned turn it is about, not on any three changes."""
        idle, turn = ActiveStatesTests.saved((("m", "Idle"),)), ActiveStatesTests.saved((("m", "CannedTurnState"),))
        with self.assertRaisesRegex(AssertionError, "entered CannedTurnState 0 times"):
            self.run_expect(self.games(replies=lambda name, call: {"state": idle}), field="CannedTurnState")
        result = self.run_expect(self.games(replies=lambda name, call: {"state": turn if call % 3 == 0 else idle}),
                                 field="CannedTurnState", value=1, seconds=1.5, within=2.0)
        self.assertGreaterEqual(result["entered"], 1)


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


class GraphTraceObservers(unittest.TestCase):
    def test_graph_trace_attaches_and_releases_each_native_observer(self):
        # Graph events come from a sink. Input acceptance and actions come from separate observers.
        play = Path(__file__).resolve().parents[1] / "Code/harness/TestHarness/Play"
        fixture = (play / "GraphFixture.cpp").read_text()
        self.assertIn('aCommand == "anim_trace"', fixture)
        for call in ("Graphs::Trace(aRequest)", "Graphs::PollTrace()", "Graphs::StopTrace()"):
            self.assertIn(call, fixture)
        trace = (play / "GraphTrace.cpp").read_text()
        for observer, callback in (("g_eventObserver", "Input"), ("g_actionObserver", "Action")):
            with self.subTest(observer=observer):
                self.assertIn(f"{observer}.store(&{callback})", trace)
                self.assertIn(f"{observer}.store(nullptr)", trace)
        self.assertIn("animationGraphEvents.RegisterSink(&s_listener)", trace)
        self.assertIn("animationGraphEvents.UnRegisterSink(&s_listener)", trace)
        for kind in ("graph", "input", "action"):
            self.assertIn(f'"kind", "{kind}"', trace)
        self.assertIn('"taken", aTaken', trace)


class LockOrderPassThroughTests(unittest.TestCase):
    def test_every_pass_through_hook_fits_the_list(self):
        # A hook past the list reads as ours: the engine's own lock orders then fail flows.
        root = Path(__file__).resolve().parent.parent
        header = (root / "Code/hooks/BSCore/LockOrderAttribution.h").read_text()
        limit = int(re.search(r"kMaxPassThrough = (\d+)", header).group(1))
        calls = sum(path.read_text(errors="ignore").count("LockOrder::IgnoreFrames(") for layer in ("hooks", "engine", "plugin", "harness") for path in (root / "Code" / layer).rglob("*.cpp"))
        self.assertGreater(calls, 0)
        self.assertLessEqual(calls, limit)

    def test_ignored_hooks_never_pass_real_pointer(self):
        # Passing &Real/Real to a callback emits out-of-line Detour::Real and leaves both
        # Detour::Real and the callback frame above the ignored Hook, defeating IgnoreFrames.
        # Only CheckItem and MoveJob may pass &Real, and only because their std::optional
        # callbacks return std::nullopt on pass-through so Hook calls Real directly; &Real is
        # only invoked when our callback rewrites the condition or runs the player's own move
        # (where our callback frame intentionally marks the stack as [ours]). Dispatch (36991) may pass &Real only for
        # a kill, and must call Real(apTask) itself on every other task: in the c55864885 plugin that call is the
        # trampoline inlined into Hook (Pairs.cpp:209, no Detour::Real frame); &Real reaches our callback for kills only.
        allowed = {"Code/hooks/Intercepts/Scripts.cpp:CheckItem", "Code/hooks/Intercepts/Scripts.cpp:MoveJob",
                   "Code/hooks/Intercepts/Pairs.cpp:Dispatch"}
        shapes = {"Code/hooks/Intercepts/Pairs.cpp:Dispatch":
                  r"^\s*static constexpr bool kRecorded = false;\s*static void Hook\(const BSPackedTask\* apTask\)\s*\{\s*"
                  r"if \(s_callbacks\.dispatch && apTask->type == BSPackedTask::kKill\)\s*"
                  r"return s_callbacks\.dispatch\(apTask, &Real\);\s*Real\(apTask\);\s*\}\s*$"}
        root = Path(__file__).resolve().parent.parent
        broken = []
        checked_allowed = set()
        for path in sorted((root / "Code/hooks").rglob("*.cpp")):
            text = path.read_text(errors="ignore")
            ignored = {
                entry.split("<", 1)[0]
                for entry in re.findall(r"LockOrder::IgnoreFrames\((?:Hooks::)?EntryOf<([^>]+)>\(\)\)", text)
            }
            if not ignored:
                continue
            for match in re.finditer(r"struct\s+(\w+)\s*:\s*(?:Hooks::)?Detour<[^>]+>\s*\{(.*?)\n\};", text, re.S):
                name, body = match.group(1), match.group(2)
                if name not in ignored:
                    continue
                if re.search(r"[,(]\s*&?(?:Detour<[^>]+>::|Command::)?Real\b", body):
                    key = f"{path.relative_to(root)}:{name}"
                    if key in shapes:
                        self.assertRegex(body, shapes[key], f"{key} passes Real beyond the proven kill-only shape")
                        checked_allowed.add(key)
                    elif key in allowed:
                        self.assertRegex(body, r"if\s*\(\s*const\s+auto\s+\w+\s*=\s*calls->(?:condition|move)\([^)]*&Real\)\s*\)\s*return\s+\*\w+;\s*return\s+Real\(")
                        checked_allowed.add(key)
                    else:
                        broken.append(key)
        self.assertEqual(checked_allowed, allowed)
        self.assertEqual(broken, [], f"Ignored pass-through hooks pass Real to a callback: {broken}")


class HeadTrackComparisonTests(unittest.TestCase):
    """ai_state.head_track: compared only where the engine reads the slots (compare_field)."""

    @staticmethod
    def differs(owner, copy):
        from coop_harness.comparisons import compare_field
        return compare_field("ai_state.head_track", owner, copy, {"player": False, "identity": {}})

    def test_unread_on_either_game_is_no_difference(self):
        # Skyrim: a killed wolf's copy holds each game's own player in slot 0; the engine reads neither.
        self.assertIsNone(self.differs("unread", ["session 2"]))
        self.assertIsNone(self.differs(["session 1"], "unread"))
        self.assertIsNone(self.differs("unread", "unread"))

    def test_read_on_both_compares_the_target(self):
        self.assertEqual(self.differs(["session 1"], ["session 2"]), "differs")
        self.assertEqual(self.differs([], ["session 2"]), "differs")
        self.assertIsNone(self.differs(["session 1"], ["session 1"]))

    def test_alternation_is_each_games_own(self):
        # Slot 2 alone on the game whose player is spoken to, slots 2 and 0 on the other.
        self.assertIsNone(self.differs(["session 1"], ["session 1", "session 2"]))
        # Ralof in Helgen's scene, 2026-12-20: the owner looked at its slot 0 under slot 2, and its copy showed that.
        self.assertIsNone(self.differs(["session 1", "session 2"], ["session 2"]))
        self.assertEqual(self.differs(["session 3"], ["session 1", "session 2"]), "differs")
        self.assertEqual(self.differs(["session 1", "session 3"], ["session 1", "session 2"]), "differs")

    def test_one_side_unread_is_named(self):
        from coop_harness.comparisons import head_track_one_sided
        actor = lambda role, shut: {"role": role, "mod": {"session_id": 1}, "ai": {"head_track_shut": shut}, "player": False, "identity": {}}
        lines = head_track_one_sided({"host": {"7": actor("own", None)}, "client": {"8": actor("copy", "out of range")}})
        self.assertEqual(len(lines), 1)
        self.assertIn("unread on client (out of range)", lines[0])
        self.assertEqual(head_track_one_sided({"host": {"7": actor("own", "knocked")}, "client": {"8": actor("copy", "race")}}), [])
        # Session -1: a held copy and an unlinked own actor are no pair.
        unlinked = lambda role, shut: {**actor(role, shut), "mod": {"session_id": -1}}
        self.assertEqual(head_track_one_sided({"host": {"7": unlinked("own", None)}, "client": {"8": unlinked("copy", "race")}}), [])


class ProfileBudgetTests(unittest.TestCase):
    """coop_test.py profile: a vanilla game's window from its histogram, and the budget verdicts."""

    def window(self, long_frames=0, earlier_load=False):
        before, after = {"histogram": [0] * 1291, "time": 0, "stalls": 1}, {"histogram": [0] * 1291, "time": 60, "stalls": 4, "perf": {}}
        before["histogram"][16] = 500  # before the window: must not count
        if earlier_load:
            before["histogram"][1290] = 1  # a 52 s load before the window
            after["histogram"][1290] = 1
        after["histogram"][16] = 500 + 900
        after["histogram"][33] = 90
        after["histogram"][1000 + 30] += long_frames  # 4000-4100 ms
        return before, after

    def test_percentiles_are_the_windows(self):
        from coop_harness.profiling import histogram_percentiles
        before, after = self.window()
        self.assertEqual(histogram_percentiles(before, after), {"p50": 16.5, "p95": 33.5, "p99": 33.5, "max": 34.0})
        self.assertEqual(histogram_percentiles(after, after), {})

    def test_long_frames_keep_their_size(self):
        from coop_harness.profiling import histogram_percentiles
        before, after = self.window(long_frames=20)  # 2% of the window's frames at about 4 s
        self.assertEqual(histogram_percentiles(before, after)["p99"], 4050.0)
        before, after = self.window(long_frames=1, earlier_load=True)
        self.assertEqual(histogram_percentiles(before, after)["max"], 4100.0)  # not the earlier load's

    def test_budget_says_which_limit(self):
        from coop_harness.profiling import check_budget, histogram_percentiles, parse_budget
        before, after = self.window()
        after["perf"]["frame_ms"] = histogram_percentiles(before, after)
        game = Mock(); game.name = ""
        verdicts = check_budget(parse_budget("p95=33,p99=70,stalls_per_min=6"), [game], {"": before}, {"": after})
        self.assertEqual([within for _, within in verdicts], [False, True, True])
        self.assertIn("host p95 33.5 (budget 33): OVER", verdicts[0][0])
        with self.assertRaises(ValueError):
            parse_budget("median=3")

    def test_wine_paths(self):
        from coop_harness.profiling import windows_path
        if os.name == "nt":
            self.skipTest("Wine's drives")
        self.assertEqual(str(windows_path("Z:\\a\\b.txt")), "/a/b.txt")
        self.assertIsNone(windows_path("C:\\windows\\ntdll.dll"))
        self.assertEqual(str(windows_path("C:\\windows\\ntdll.dll", "/p/drive_c")), "/p/drive_c/windows/ntdll.dll")



class BountyMessage(unittest.TestCase):
    """expect_bounty_message counts only lines shown after the mark (docs/re/systems/crime.md, "Every player hears the bounty")."""

    def run_expect(self, host, guest):
        session = Session()
        self.addCleanup(session.close)
        replies = {"": host, "client": guest}
        session.player_command = lambda instance, command: dict(replies[instance], ok=True)
        return session.expect_bounty_message(mark={"host": 3, "guest": 3}, seconds=0.2)

    def test_a_stale_identical_guest_line_does_not_count(self):
        line = "5 bounty added to Whiterun"
        with self.assertRaises(TestFailure):
            self.run_expect({"messages": ["a", line, "b", line], "shown": 4},
                            {"messages": [line, "x", "y"], "shown": 3})

    def test_a_new_guest_line_counts(self):
        line = "5 bounty added to Whiterun"
        self.assertEqual(self.run_expect({"messages": ["a", "b", "c", line], "shown": 4},
                                         {"messages": ["x", "y", "z", line], "shown": 4}), {"line": line})

    def test_a_host_line_before_the_mark_is_not_the_report(self):
        with self.assertRaises(TestFailure):
            self.run_expect({"messages": ["5 bounty added to Whiterun", "b", "c"], "shown": 3},
                            {"messages": ["5 bounty added to Whiterun"], "shown": 4})


class UndrawnBodies(unittest.TestCase):
    """A copy's skeleton is its last drawn pose while its 3D is culled: nobody sees it."""

    LYING = {"player": True, "pose": {"floor_gap": 0.0, "pelvis": 9.0, "head": 16.0}, "state": {}, "placement": {}}

    def test_a_drawn_body_lying_while_it_should_stand_is_a_problem(self):
        from coop_harness.comparisons import body_problems
        self.assertEqual(len(body_problems(self.LYING)), 1)

    def test_an_undrawn_bodys_skeleton_is_not_judged_but_its_feet_are(self):
        from coop_harness.comparisons import body_problems
        self.assertEqual(body_problems(self.LYING, bones=False), [])
        sunk = dict(self.LYING, pose={"floor_gap": -30.0, "pelvis": 41.0, "head": 94.0})
        self.assertEqual(len(body_problems(sunk, bones=False)), 1)


class RidersBadClips(unittest.TestCase):
    """riders_smooth: a span of samples with no clip (a T-pose) is judged from its first sample, not sample to sample."""

    @staticmethod
    def samples(bad_seconds, rate=60):
        frames = [{"kind": "clips", "actor": 0x14, "t": int(i * 1e6 / rate), "clips": []} for i in range(int(bad_seconds * rate))]
        return frames + [{"kind": "clips", "actor": 0x14, "t": int(len(frames) * 1e6 / rate), "clips": ["idle"],
                          "detail": {"idle": {"loaded": True}}}]

    def test_a_second_with_no_clip_then_recovery_is_a_problem(self):
        from coop_harness.checks.riders import bad_clip_spans
        problems = bad_clip_spans("client", self.samples(1.2))
        self.assertEqual(len(problems), 1)
        self.assertIn("no clip playing for 1.2", problems[0])

    def test_a_blink_shorter_than_the_limit_passes(self):
        from coop_harness.checks.riders import bad_clip_spans
        self.assertEqual(bad_clip_spans("client", self.samples(0.05)), [])


class SourceTags(unittest.TestCase):
    def test_a_file_takes_its_listing_else_its_pattern_else_its_deepest_folder(self):
        # SaveTransfer has its own tags even though it also matches *Save* inside join.
        for suffix in ("h", "cpp"):
            self.assertEqual(tags_for(f"Code/sync/join/SaveTransfer.{suffix}"),
                             {"join", "load", "network", "save", "steam"})
        self.assertEqual(tags_for("Code/sync/join/rules/SaveRequests.cpp"), {"join", "load", "save"})
        self.assertEqual(tags_for("Code/sync/combat/Brand_New.cpp"), {"combat"})
        self.assertIn("core", tags_for("Code/sync/game/Actors.cpp"))
        self.assertEqual(tags_for("Code/plugin/Ui/Deep/Er/New.cpp"), {"session", "ui"})
        self.assertEqual(tags_for("Code/plugin/Diagnostics/New.cpp"), set())  # no duo flow
        self.assertEqual(tags_for("Code/adapters/.clang-tidy"), set())
        self.assertEqual(tags_for("Code/tests/unit/combat/fight_tests.cpp"), set())
        self.assertEqual(tags_for("scripts/anything.py"), {"core"})
        self.assertIsNone(tags_for("Elsewhere/New.cpp"))

    def test_listings_still_match_sources_after_a_move(self):
        from fnmatch import fnmatchcase
        paths = [p.relative_to(ROOT) for p in (ROOT / "Code").rglob("*") if p.is_file()]
        paths.extend(p.relative_to(ROOT) for p in ROOT.glob("*.lua"))
        files = {p.as_posix() for p in paths}
        stems = {p.with_suffix("").as_posix() for p in paths}
        self.assertFalse(FILE_TAGS.keys() - files - stems)
        for folder in FOLDER_TAGS:
            self.assertTrue((ROOT / folder).is_dir(), folder)
        for pattern, _ in PATTERN_TAGS:
            self.assertTrue(any(fnmatchcase(path, pattern) for path in files), pattern)

    def test_a_features_files_select_its_flows(self):
        session = Session()
        self.addCleanup(session.close)
        session.validate_source_tags()
        for path, flow in (
            ("Code/sync/tools/rules/Developer.cpp", "native-tools"),
            ("Code/sync/travel/rules/Travel.h", "party-stacks-on-arrival"),
            ("Code/sync/holders/rules/Barter.cpp", "native-barter"),
            ("Code/sync/head_tracking/rules/Looks.cpp", "npc-looks-at-guest-talker"),
            ("Code/sync/party/rules/Rewards.cpp", "quest-gold-turn-in-guest"),
            ("Code/sync/game/Actors.cpp", "copy-poses-every-frame-guest"),
            ("Code/sync/game/Arrival.cpp", "quest-gold-turn-in-guest"),
            ("Code/sync/game/Justice.cpp", "guest-guard-arrest-fine"),
            ("Code/sync/game/Riding.cpp", "native-mounts"),
            ("Code/sync/game/Transfers.cpp", "alias-item-guest-drops"),
            ("Code/sync/game/Transfers.cpp", "native-physics"),
            ("Code/sync/game/Transfers.cpp", "dialogue-picker-gets-speech-experience"),
            ("Code/sync/game/Transfers.cpp", "native-barter"),
            ("Code/adapters/Actors/Outfit.cpp", "player-equipment-guest"),
            ("Code/adapters/Mounts/Bindings.cpp", "native-mounts"),
            ("Code/hooks/Intercepts/FormIds.cpp", "party-save"),
            ("Code/hooks/Intercepts/Pairs.cpp", "kill-moves-cross"),
            ("Code/hooks/Intercepts/Stealth.h", "guest-eye-is-hosts"),
            ("Code/encoding/Messages/SorceryMessages.h", "guest-summons-familiar"),
            ("Code/encoding/Values/GraphPlayback.h", "copy-poses-every-frame-guest"),
            ("Code/plugin/Play/Storage.cpp", "guest_keeps_own_state_on_reload"),
            ("Code/harness/TestHarness/Play/MenuProbe.cpp", "guest-journal-keeps-world-running"),
        ):
            with self.subTest(path):
                self.assertTrue((ROOT / path).is_file())
                # As in command_affected, core recommends a full run and selects no individual scenario.
                tags = tags_for(path) - {"core"}
                self.assertTrue(tags, "an empty filter would list every scenario")
                plan = session.scenario_plan([], ",".join(sorted(tags)))
                self.assertIn(flow, set(plan.selected) | {f.name for f in plan.separate})

    def test_affected_runs_only_targeted_flows_once_and_respects_fixture_and_account_limits(self):
        session = Session()
        self.addCleanup(session.close)
        args = argparse.Namespace(check=False, run=True, dry_run=True, files=[
            "Code/sync/game/Game.cpp", "Code/tests/games/anything.cpp", "docs/notes.md",
            "Code/sync/mounts/Mounts.cpp", "Code/hooks/Intercepts/Mounts.h", "Code/adapters/Steam/Steam.cpp",
        ])
        output = io.StringIO()
        with patch("coop_harness.runner.CLIENT_USER", ""), contextlib.redirect_stdout(output):
            session.command_affected(args)
        listed, dry_run = output.getvalue().split("Would run scenario --tag ")
        self.assertIn("core changed:", listed)
        self.assertNotIn("Code/tests/", listed)
        self.assertNotIn("docs/", listed)
        self.assertEqual(dry_run.splitlines()[0], "join,mounts,movement,steam")
        self.assertEqual(dry_run.splitlines().count("  two-players-race-for-horse"), 1)
        for excluded in ("native-mounts", "guest-horse-in-trap", "guest-joins-by-invite", "journey-first-session"):
            self.assertNotIn(excluded, dry_run)


class LocalPaths(unittest.TestCase):
    """scripts/local_paths.py: the environment, then ~/.config/skyrimcoop/paths.env, then Steam's default."""
    SCRIPT = Path(__file__).resolve().parent / "local_paths.py"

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


class VoiceWatching(unittest.TestCase):
    """coop_harness/voice_watch.py and the voice verbs: one watch's samples, layered lines, cleanup."""

    def test_a_line_started_over_one_still_playing_is_layered(self):
        from coop_harness.voice_watch import layered
        rows = [{"sound": 1, "seconds": 8.0}, {"sound": 2, "before_left": 0.03}, {"sound": 3, "before_left": 4.2}]
        self.assertEqual([row["sound"] for row in layered(rows)], [3])

    def test_a_watch_records_each_new_sound_once(self):
        from coop_harness.voice_watch import VoiceWatch
        reads = iter([{"sound": 5, "seconds": 2.0}] * 3 + [{"sound": -1}] + [{"sound": 6, "seconds": 3.0}] * 50)
        watch = VoiceWatch(lambda: next(reads, {"sound": 6, "seconds": 3.0}), interval=0.001)
        deadline = time.monotonic() + 2
        while watch.sounds[-1] != 6 and time.monotonic() < deadline:
            time.sleep(0.005)
        result = watch.stop()
        self.assertEqual(result["sounds"], [5, 6])
        self.assertEqual(result["rows"][1]["before_left"], -1)  # the line before had ended (-1: no sound read last)

    def test_marking_again_stops_the_first_watch_and_unstage_stops_the_last(self):
        session = Session.__new__(Session)
        session.voice = lambda instance, form: {"sound": form, "seconds": 1.0}
        session.resolve = lambda name, game: {"a": 11, "b": 22}[name]
        session.freeze_world = Mock()
        self.addCleanup(session.voice_unwatch)
        session.voice_mark("a")
        first = session.VOICE_WATCH
        session.voice_mark("b")
        self.assertFalse(first._thread.is_alive())
        time.sleep(0.15)
        self.assertEqual(session.voice_lines()["sounds"], [22])
        session.voice_mark("a")
        manual = session.VOICE_WATCH
        self.assertEqual(session.voice_unwatch()["sounds"], [11])
        self.assertFalse(manual._thread.is_alive())
        session.voice_mark("b")
        last = session.VOICE_WATCH
        session.unstage()
        self.assertFalse(last._thread.is_alive())
        self.assertIsNone(session.voice_unwatch())
        session.freeze_world.assert_called_once_with(False)

    def test_expecting_needs_a_line_at_the_mark(self):
        session = Session.__new__(Session)
        session.voice = lambda instance, form: {"sound": -1}
        session.resolve = lambda name, game: 1
        session.failure = TestFailure
        self.addCleanup(session.voice_unwatch)
        session.voice_mark("a", wait=0)
        with self.assertRaises(TestFailure):
            session.expect_no_line_layered()


class TestSpeedAndTiers(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    def test_gate_includes_all_approved_launches_and_heavy_flows_stay_opt_in(self):
        from coop_harness.suite import select
        with (ROOT / "scripts/duo_scenarios.tsv").open() as ledger:
            rows = csv.DictReader(ledger, delimiter="\t", quoting=csv.QUOTE_NONE)
            approved = {row["destination"] for row in rows if row["gate_after"]}
        gate = self.session.scenario_plan([], "gate")
        self.assertEqual({flow.name for flow in select(self.session.registry, (), "gate")}, approved)
        self.assertEqual(set(gate.selected) | {flow.name for flow in gate.separate}, approved)
        default_names = set(self.session.scenario_names([], None))
        heavy_names = set(self.session.scenario_names([], "heavy"))
        self.assertFalse(default_names & heavy_names)
        self.assertTrue(set(gate.selected) <= default_names)
        self.assertIn("save-load-gate", heavy_names)
        self.assertNotIn("save-load-gate", approved)
        self.assertIn("dialogue-guest-barter-return-accepts-choice", gate.selected)
        self.assertEqual(self.session.scenario_names(["kill-moves-every"], None), ["kill-moves-every"])

    def test_journey_tier_registration_and_selection(self):
        expected = {"journey-first-session", "journey-town-visit", "journey-dungeon-trip"}
        journey_names = set(self.session.scenario_names([], "journey"))
        default_names = set(self.session.scenario_names([], None))
        gate_names = set(self.session.scenario_names([], "gate"))
        heavy_names = set(self.session.scenario_names([], "heavy"))
        self.assertEqual(journey_names, expected)
        self.assertTrue(journey_names <= default_names)
        self.assertFalse(journey_names & heavy_names)
        self.assertFalse(journey_names & gate_names)
        self.assertEqual(set(self.session.scenario_names([], "gate,journey")), gate_names | journey_names)
        for name in expected:
            self.assertEqual(self.session.registry[name].fixture, "baseline")
        self.assertNotIn("journey-first-session", self.session.scenario_names([], "session"))

    def test_flow_history_recording_and_admission_streak(self):
        from coop_harness.runner import FlowResult, read_history, summarize_history
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "flow-history.jsonl"
            self.session.history_path = lambda: path
            self.session.fold_local_history = lambda: None  # this checkout's own runs stay out of the count
            self.session.registry.add("demo-flow", [], Mock(), doc="test")

            def record(success, shuffled, commit):
                failures = [] if success else [("action", TestFailure("boom"))]
                result = FlowResult("demo-flow", 4.25, failures, True, {}, commit=commit, harness_commit=commit,
                                    launch_dirty=False, harness_dirty=False)
                self.session.record_flow_history(result, shuffled=shuffled, seed=123)

            for ok, shuf in ((True, False), (True, True), (False, True), *([(True, True)] * 5)):
                record(ok, shuf, "abc1234")
            records = read_history(path)
            self.assertEqual(len(records), 8)
            stats = summarize_history(records, gate_streak=5)["demo-flow"]
            self.assertEqual((stats["runs"], stats["passes"]), (8, 7))
            self.assertEqual(stats["shuffled_streak"], 5)
            self.assertTrue(stats["gate_ready"])
            record(True, True, "def5678")
            stats = summarize_history(read_history(path), gate_streak=5)["demo-flow"]
            self.assertEqual((stats["shuffled_streak"], stats["gate_ready"]), (1, False))
            record(False, False, "def5678")
            self.assertEqual(summarize_history(read_history(path), gate_streak=5)["demo-flow"]["shuffled_streak"], 0)

    def test_history_without_clean_revision_evidence_never_qualifies(self):
        from coop_harness.runner import summarize_history
        for missing in ("commit", "gate_eligible"):
            row = dict(name="old", passed=True, shuffled=True, commit="abc", gate_eligible=True)
            row.pop(missing)
            self.assertFalse(summarize_history([row] * 5)["old"]["gate_ready"])

    def test_flow_history_is_the_main_checkouts_and_interleaved_commits_keep_their_streaks(self):
        from coop_harness.runner import summarize_history
        with patch.dict(os.environ, {"COOP_DUO_HOME": "/shared/coop-test"}):
            self.assertEqual(self.session.history_path(), Path("/shared/coop-test/flow-history.jsonl"))
        # A checkout's own older history joins the shared file once, however often it is folded.
        from coop_harness.runner import read_history
        with tempfile.TemporaryDirectory() as directory:
            local, shared = Path(directory) / "local", Path(directory) / "shared"
            local.mkdir()
            row = {"ts": "2026-12-01T20:14:35", "name": "f", "seconds": 1.0, "passed": True, "commit": "abc"}
            (local / "flow-history.jsonl").write_text(json.dumps(row) + "\n")
            with patch("coop_harness.runner.TEST_HOME", local), patch.dict(os.environ, {"COOP_DUO_HOME": str(shared)}):
                self.session.fold_local_history()
                self.session.fold_local_history()
                self.assertEqual([r["name"] for r in read_history(shared / "flow-history.jsonl")], ["f"])
        # Two worktrees' shuffled passes at two commits, interleaved: each commit's streak counts its own.
        records = [{"name": "f", "passed": True, "shuffled": True, "commit": c, "gate_eligible": True} for c in ("a", "b") * 3]
        self.assertEqual(summarize_history(records)["f"]["shuffled_streak"], 3)

    def test_reset_clears_a_shout_the_baseline_has_none_of(self):
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(return_value={}))
        session.game, session.run_console, session.put_player = Mock(return_value=game), Mock(), Mock()
        session.menus, session.apply_session_inis = Mock(return_value=set()), Mock()
        session.game_state = Mock(return_value={})
        session.player_snapshot = Mock(return_value={
            "equipment": [0x12E46], "state": {}, "values": {},
            "placement": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 1.57]}})
        session.player_record = Mock(return_value={"magic": {"shout": "0:13E07"}})
        home = {"position": [0.0, 0.0, 0.0], "heading": 1.57, "equipment": [0x12E46], "values": {}, "voice": "0:0"}
        session.reset_player("", home)
        game.rpc.assert_any_call({"cmd": "unequip_all"})
        session.run_console.assert_called_with("player.equipitem 00012E46", _game=game)
        # 38899 (unequip_all) never touches the voice slot: it is cleared as its own step (2026-12-17).
        game.rpc.assert_any_call({"cmd": "clear_voice"})
        # A baseline with a voice gets it back by equipping it, and a slot that is already right is left alone.
        for now, baseline in (("0:13E07", "0:2F7BA"), ("0:0", "0:0")):
            game.rpc.reset_mock()
            session.player_record.return_value = {"magic": {"shout": now}}
            session.player_snapshot.return_value["equipment"] = []
            session.reset_player("", home | {"voice": baseline})
            self.assertNotIn({"cmd": "clear_voice"}, [each.args[0] for each in game.rpc.call_args_list])

    def test_reset_makes_an_invisible_player_seen_again(self):
        # A failed guest-ivarstead-jail-mouse left the host invisible: the next flow's witness never saw it (2026-12-05).
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(side_effect=lambda r: {"level": 1.0} if r == {"cmd": "skill", "actor": 0x14, "index": 54} else {}))
        session.game, session.run_console, session.put_player = Mock(return_value=game), Mock(), Mock()
        session.menus, session.apply_session_inis = Mock(return_value=set()), Mock()
        session.game_state = Mock(return_value={})
        session.player_snapshot = Mock(return_value={
            "equipment": [], "state": {}, "values": {},
            "placement": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 1.57]}})
        session.player_record = Mock(return_value={"magic": {"shout": "0:0"}})
        session.reset_player("", {"position": [0.0, 0.0, 0.0], "heading": 1.57, "equipment": [], "values": {}})
        session.run_console.assert_called_with("player.setav invisibility 0", _game=game)

    def test_reset_skips_aligned_angles_and_always_sets_the_world(self):
        session = self.session
        game = Mock(held_buttons=set(), rpc=Mock(return_value={}))
        session.game = Mock(return_value=game)
        session.run_console = Mock()
        session.console_on = Mock()
        session.put_player = Mock()
        session.menus = Mock(return_value=set())
        session.apply_session_inis = Mock()
        # Aligned heading and zero pitch: no setini and no setangle calls.
        session.player_snapshot = Mock(return_value={
            "equipment": [], "state": {}, "values": {"health": 100, "magicka": 100, "stamina": 100},
            "placement": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 1.57]},
        })
        home = {"position": [0.0, 0.0, 0.0], "heading": 1.57, "equipment": [], "values": {}}
        session.player_record = Mock(return_value={"magic": {"shout": "0:0"}})
        session.reset_player("", home)
        self.assertEqual(session.run_console.call_count, 0)
        # Off heading or missing rotation: setangle runs.
        session.player_snapshot.return_value["placement"]["rotation"] = [0.25, 0.0, 0.0]
        session.reset_player("", home)
        cmds = [c.args[0] for c in session.run_console.call_args_list]
        self.assertEqual(cmds, ["player.setangle z 90", "player.setangle x 0"])
        # The world is set every time: a status read just after a load is from before it.
        t = {"year": 201, "month": 7, "day": 17, "hour": 12.0, "scale": 20.0}
        session.game_state = Mock(return_value={"weather": 0x81A, "time": dict(t), "online": True})
        session.reset_world({"world": {"weather": 0x81A, "time": t}})
        self.assertEqual([c.args[1].split()[0:2] for c in session.console_on.call_args_list],
                         [["fw", "81A"], ["set", "gameyear"], ["set", "gamemonth"], ["set", "gameday"],
                          ["set", "gamehour"], ["set", "timescale"]])

    def test_incremental_replay_refusals_seek_and_rotation_fallback(self):
        from coop_harness.common import log_time
        with tempfile.TemporaryDirectory() as directory:
            paths = {game: Path(directory) / f"{game or 'host'}.log" for game in ("", "client")}
            self.session.plugin_log = lambda game: paths[game]
            old_line = "[2026-10-30 14:59:58.000] [debug] Copy FF001111 refused replayed action 1 'Old' (weapon state 0)\n"
            new_line = "[2026-10-30 15:00:00.000] [debug] Copy FF001234 refused replayed action 7F8E3 'IdleStopInstant' (weapon state 0)\n"
            paths[""].write_text(old_line)
            paths["client"].write_text(old_line)
            marks = self.session.replay_refusals_mark()
            with paths["client"].open("a") as fh:
                fh.write(new_line)
            # `since` earlier than both, yet old_line before mark offset is not re-read.
            line = self.session.replay_refusals_line(log_time("2026-10-30 14:59:00.000"), marks=marks)
            self.assertEqual(line, "client FF001234 IdleStopInstant x1")
            # Truncated / rotated file falls back to reading rotated logs.
            paths["client"].with_name("client.1.log").write_text(new_line)
            paths["client"].write_text("")
            line2 = self.session.replay_refusals_line(log_time("2026-10-30 14:59:00.000"), marks=marks)
            self.assertEqual(line2, "client FF001234 IdleStopInstant x1")

    def test_sample_worlds_concurrent_returns_expected_shape(self):
        self.session.world_state = Mock(side_effect=lambda inst: {1: {"id": 1, "inst": inst}})
        host, guest, host_again, guest_again = self.session.sample_worlds(idle_samples=1)
        self.assertEqual(host[1]["inst"], "")
        self.assertEqual(guest[1]["inst"], "client")
        self.assertEqual(len(host_again), 1)
        self.assertEqual(len(guest_again), 1)

    def test_graph_watch_pause_and_resume(self):
        ctx = self.session
        ctx.game("").read_status = Mock(return_value={"world": {}})
        ctx.game("client").read_status = Mock(return_value={"world": {}})
        watch = ctx.graph_watch_start(every=0.01, paused=True)
        try:
            time.sleep(0.03)
            self.assertEqual(watch["seen"], {})
            ctx.graph_watch_resume(watch)
            time.sleep(0.03)
            self.assertEqual(ctx.graph_watch_pause(watch), "")
        finally:
            self.assertEqual(ctx.graph_watch_stop(watch), "")


class TestAuditScenarioFixes(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    def test_strafe_stutters_skips_uneven_frames_and_catches_real_stutters(self):
        from coop_harness.checks.movement import strafe_stutters
        dt = 1.0 / 60.0
        owner = [(i * dt, i * dt * 400.0) for i in range(90)]
        owner_lengths = {t: dt for t, _ in owner}
        # Genuine 60 fps stutter on frame 45: speed drops to 120 (< 400 * 0.65) while frame gaps stay <= 30 ms.
        copy = [(i * dt, i * dt * 400.0) for i in range(90)]
        copy[45] = (45 * dt, copy[44][1] + 2.0)
        copy[46:] = [(i * dt, copy[45][1] + (i - 45) * dt * 400.0) for i in range(46, 90)]
        copy_lengths = {t: dt for t, _ in copy}
        found, judged = strafe_stutters(owner, copy, 0.0, owner_lengths=owner_lengths, copy_lengths=copy_lengths)
        self.assertTrue(found)
        self.assertGreater(judged, 30)
        # A wall-clock gap > 30 ms on the copy masks that frame and its immediate neighbours.
        stalled = [(i * dt if i < 45 else i * dt + 0.05, x) for i, (_, x) in enumerate(copy)]
        stalled_lengths = {t: (0.04 if i == 45 else dt) for i, (t, _) in enumerate(stalled)}
        self.assertEqual(
            strafe_stutters(owner, stalled, 0.0, owner_lengths=owner_lengths, copy_lengths=stalled_lengths)[0], [],
        )
        # A copy at 25 fps has no even frame: nothing found, and nothing judged either, which the scenario fails on.
        slow = [(i * 0.04, 0.0) for i in range(40)]
        self.assertEqual(strafe_stutters(owner, slow, 0.0, owner_lengths=owner_lengths,
                                         copy_lengths={t: 0.04 for t, _ in slow}), ([], 0))

    def test_crime_spawn_npc_and_guest_theft_witness_bearing(self):
        from coop_harness.actions import theft as crime
        ctx = Mock()
        orgnar = {"identity": {"base": 0x13479}}
        ctx.local_player.side_effect = [{"local_actors": {}}, {"local_actors": {str(0xFF000064): orgnar}}]
        ctx.wait_for.side_effect = lambda _what, fn, _timeout: fn()
        spawned = []
        crime.spawn_npc(ctx, 0x13479, spawned, at=0xABC)
        cmds = [c.args for c in ctx.console_on.call_args_list]
        self.assertIn(("", "ABC.placeatme 13479 1"), cmds)
        self.assertIn(("", "FF000064.moveto ABC"), cmds)
        ctx.console_on.reset_mock()
        ctx.local_player.side_effect = [{"local_actors": {}}, {"local_actors": {str(0xFF0000C8): orgnar}}]
        crime.spawn_npc(ctx, 0x13479, spawned, at=None)
        self.assertEqual(ctx.console_on.call_args_list[0].args, ("", "player.placeatme 13479 1"))

        # Check the guest's placement bearing (45 deg, not 20 deg) via an early sentinel after placement.
        t_ctx = Mock()
        # The host east of Orgnar: north was blocked.
        t_ctx.local_player.return_value = {"local_actors": {"999": {"session_id": 1}}, "position": [100, 0, 0]}
        t_ctx.host_npc_state.return_value = {"session_id": 1, "position": [0, 0, 0]}
        t_ctx.copy_of.return_value = 0x555
        t_ctx.wait_for.side_effect = TestFailure("stop_after_placement")
        with patch.object(crime, "spawn_npc", return_value=0x999):
            with self.assertRaises(TestFailure):
                crime.isolate_guest(t_ctx, [])
        client_places = [c for c in t_ctx.place_before.call_args_list if c.args[0] == "client"]
        # The guest 45 deg on from the host's side, not from a fixed north: a north fallback near the host bumps it.
        self.assertEqual(client_places[0].kwargs.get("bearing"), 135)
        # Orgnar turns to where the host stands (east), not to a fixed north a blocked bearing misses.
        self.assertIn(("", "999.setangle z 90.0"), [c.args for c in t_ctx.console_on.call_args_list])

    def test_crime_stand_by_takes_a_clear_bearing(self):
        from coop_harness.actions.crime import CrimeActions
        ctx = Mock()
        ctx.clear_way.side_effect = lambda _game, bearings, _gap: bearings[1]
        # The host's copy stands 40 units off the guest: the NPC goes where the guest's rays looked, not off the copy.
        places = {("client", 0x14): [0, 0, 0], ("client", 0xBEEF): [0, 50, 0], ("", 0xC0): [40, 0, 0]}
        ctx.place_of.side_effect = lambda game, ref: places[(game, ref)]
        ctx.wait_for.side_effect = lambda _what, fn, _timeout: fn()
        def placed():
            return [c.args for c in ctx.console_on.call_args_list[-3:]]
        # North first, the next clear bearing when the rays find it blocked: 45 here, 100 units north-east.
        self.assertEqual(CrimeActions.stand_by(ctx, 0xAB, 0xC0, "client", 100), 45)
        self.assertEqual(placed(), [("", "AB.moveto C0"), ("", "AB.setpos x 71"), ("", "AB.setpos y 71")])
        self.assertEqual(ctx.clear_way.call_args.args[0], "client")
        # Aside of what the player faces (north): beside it first (east, west), never ahead in its way.
        CrimeActions.stand_by(ctx, 0xAB, 0xC0, "client", 100, aside_of=0xBEEF)
        self.assertEqual(ctx.clear_way.call_args.args[1], [90, 270, 135, 225, 180])
        self.assertEqual(placed()[1:], [("", "AB.setpos x -100"), ("", "AB.setpos y 0")])

    def test_crime_guard_arrest_stocks_the_chest_it_steals_from(self):
        from unittest.mock import call
        from coop_harness.actions import theft as crime
        from coop_harness.scenarios.items import guest_guard_arrest_fine
        ctx = Mock(cleanup_errors=[])
        ctx.player_cell.return_value = 0x123
        ctx.container_items.return_value = {}
        ctx.item_count.return_value = 0
        ctx.player_golds.return_value = {"": 100, "client": 100}
        ctx.player_command.side_effect = lambda game, req: (
            {"references": [{"id": crime.SMALL_CHEST, "owner": 0}]} if req["cmd"] == "world_state" else {"level": 0})
        ctx.crime_command.return_value = {"warnings": 0, "sentence": 0, "bounty": []}
        ctx.local_player.return_value = {"position": [0, 0, 0], "local_actors": {}}
        ctx.host_npc_state.return_value = {"session_id": 1, "position": [0, 100, 0]}
        def wait_for(what, fn, *_args, **_kw):
            if what == "the guest's container menu lists the chest":
                raise TestFailure("stop before the theft")
            return True
        ctx.wait_for.side_effect = wait_for
        with patch.object(crime, "spawn_npc", return_value=0x999):
            with self.assertRaisesRegex(TestFailure, "stop before the theft"):
                guest_guard_arrest_fine.run(ctx)
        # An emptied chest's take-all steals nothing (2026-12-05): the flow stocks it before the guest opens it.
        stocked = call.console_on("", f"{crime.SMALL_CHEST:X}.additem {crime.SWEETROLL:X} 3")
        opened = call.activate_ref("client", crime.SMALL_CHEST, "chest")
        self.assertIn(stocked, ctx.mock_calls)
        self.assertEqual(ctx.mock_calls.count(opened), 1)
        self.assertLess(ctx.mock_calls.index(stocked), ctx.mock_calls.index(opened))
        ctx.tap_key.assert_not_called()
        self.assertEqual(ctx.cleanup_errors, [])

    def test_hold_respawn_hides_host_only_when_guest_stands(self):
        ctx = Mock()
        ctx.client_on_host.return_value = 0xFE
        ctx.player_command.return_value = {"level": 0}
        ctx.spawn_host_npc.return_value = (0xAAA, 7, 0xBBB)
        ctx.host_world.return_value = {"ai": {"combat_target": 0xFE}}
        ctx.wait_for.side_effect = lambda _what, fn, _timeout, **_kw: fn() or True
        CombatActions.hold_respawn(ctx, standing="client")
        cmds = [c.args for c in ctx.console_on.call_args_list]
        self.assertEqual(cmds[0], ("", "player.setav invisibility 1"))
        self.assertEqual(cmds[-1], ("", "player.setav invisibility 0"))

        # Even if waiting fails, invisibility must still be restored.
        ctx.reset_mock()
        ctx.wait_for.side_effect = TestFailure("timeout")
        with self.assertRaises(TestFailure):
            CombatActions.hold_respawn(ctx, standing="client")
        self.assertEqual(ctx.console_on.call_args_list[-1].args, ("", "player.setav invisibility 0"))

        # Host standing leaves invisibility untouched.
        ctx.reset_mock()
        ctx.host_world.return_value = {"ai": {"combat_target": 0x14}}
        ctx.wait_for.side_effect = lambda _what, fn, _timeout, **_kw: fn() or True
        CombatActions.hold_respawn(ctx, standing="")
        self.assertFalse(any("invisibility" in c.args[1] for c in ctx.console_on.call_args_list))

    def test_kill_player_keeps_the_frozen_wolf_behind_the_copy(self):
        # 20261222-000634: the wolf ran at the host before it froze and took the blow meant for the guest's copy.
        from coop_harness.actions import combat as combat_actions
        ctx = Mock()
        ctx.stage_spot.return_value = [0.0, 0.0, 0.0]
        ctx.open_spot.return_value = [100.0, 0.0, 0.0]
        ctx.actor_place.return_value = {"position": [100.0, 0.0, 0.0]}
        ctx.host_npc_state.return_value = {"position": [100.0, 300.0, 0.0]}  # north of the copy
        ctx.wait_for.side_effect = lambda _what, fn, _timeout, explain=None, **_kw: fn()
        with patch.object(combat_actions, "player_copy", return_value=0xC0), \
                patch.object(combat_actions, "wound_player"), patch.object(combat_actions, "copy_near_death"), \
                patch.object(combat_actions, "actor_dead"):
            CombatActions.kill_player(ctx, "", behind=0xAAA)
            ctx.place_before.assert_called_once_with("", 0xC0, combat_actions.MELEE_GAP, bearing=180.0)
            ctx.place_before.reset_mock()
            CombatActions.kill_player(ctx, "client")
            ctx.place_before.assert_called_once_with("client", 0xC0, combat_actions.MELEE_GAP)

    def test_hold_respawn_waits_for_standing_player_combat_before_freezing(self):
        # guest-drags-dead-host 20261221-204213: wolf.combat_target flipped to 0x14 before the host
        # entered combat; freezing immediately left HostDeaths with fighting=False so the 10 s timer fired.
        for standing, target in (("", 0x14), ("client", 0xFE)):
            with self.subTest(standing=standing):
                ctx = Mock()
                ctx.client_on_host.return_value = 0xFE
                ctx.player_command.return_value = {"level": 0}
                ctx.spawn_host_npc.return_value = (0xAAA, 7, 0xBBB)
                snapshots = [
                    {0xAAA: {"ai": {"combat_target": target}, "ai_state": {"combat": 0}},
                     target: {"ai_state": {"in_combat": False}}},
                    {0xAAA: {"ai": {"combat_target": target}, "ai_state": {"combat": 1}},
                     target: {"ai_state": {"in_combat": False}}},
                    {0xAAA: {"ai": {"combat_target": target}, "ai_state": {"combat": 1}},
                     target: {"ai_state": {"in_combat": True}}},
                ]
                polls = 0

                def host_world(form_id):
                    return snapshots[min(polls - 1, len(snapshots) - 1)].get(form_id, {})

                def wait_for(_what, fn, _timeout, explain=None, **_kw):
                    nonlocal polls
                    for _ in range(len(snapshots)):
                        polls += 1
                        if fn():
                            return True
                    raise TestFailure(explain() if explain else "timeout")

                ctx.host_world.side_effect = host_world
                ctx.wait_for.side_effect = wait_for
                CombatActions.hold_respawn(ctx, standing=standing)
                self.assertEqual(polls, 3)
                ctx.freeze.assert_called_once_with("", 0xAAA)

        # If the standing player never enters combat, hold_respawn fails setup and cleans up the wolf.
        ctx = Mock()
        ctx.client_on_host.return_value = 0xFE
        ctx.player_command.return_value = {"level": 0}
        ctx.spawn_host_npc.return_value = (0xAAA, 7, 0xBBB)
        ctx.host_world.side_effect = lambda form_id: (
            {"ai": {"combat_target": 0x14}, "ai_state": {"combat": 1}} if form_id == 0xAAA
            else {"ai_state": {"in_combat": False}})

        def fail_wait(_what, fn, _timeout, explain=None, **_kw):
            if fn():
                return True
            raise TestFailure(explain() if explain else "timeout")

        ctx.wait_for.side_effect = fail_wait
        with self.assertRaises(Inconclusive):
            CombatActions.hold_respawn(ctx, standing="")
        ctx.freeze.assert_not_called()
        cmds = [c.args for c in ctx.console_on.call_args_list]
        self.assertIn(("", "AAA.disable"), cmds)
        self.assertIn(("", "AAA.markfordelete"), cmds)

    def test_guest_cannot_load_checks_empty_load_list_and_closes_journal_on_error(self):
        from coop_harness.actions.join import JoinActions
        from coop_harness.actions.save_refusals import new_guest_visit
        from coop_harness.common import ENTER_KEY, ESCAPE_KEY, LOAD_REFUSAL
        from coop_harness.scenarios.session.guest_cannot_save import loads_are_refused
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            checkpoint = tmp / "host.ess"
            quick = tmp / "quick.ess"
            target = tmp / "guest_target.ess"
            quick_target = tmp / "guest_quick.ess"

            def make_ctx(rows, saves=0):
                checkpoint.write_bytes(b"TESV_SAVEGAME")
                checkpoint.with_suffix(".skse").write_bytes(b"SKSE")
                quick.write_bytes(b"qess")
                quick.with_suffix(".skse").write_bytes(b"qskse")
                ctx = Mock(cleanup_errors=[])
                ctx.journal_new_save.return_value = checkpoint
                ctx.make_host_quicksave.return_value = quick
                ctx.save_file.side_effect = lambda _inst, name: target if "GuestLoadRefused_" in name else quick_target
                page = {"open": False, "system": [LOAD_REFUSAL]}

                def key(_instance, code):
                    if code == ENTER_KEY:
                        page["open"] = True
                    elif code == ESCAPE_KEY:
                        page["open"] = False

                def refuse(*_args):
                    page["system"].append(LOAD_REFUSAL)

                def wait_for(what, fn, timeout, *, explain=None):
                    result = fn()
                    self.assertTrue(result, what)
                    return result

                ctx.guest.read_status.return_value = heartbeat()
                ctx.system_chat.return_value = []
                ctx.session_ui.side_effect = lambda _instance: copy.deepcopy(page)
                ctx.tap_key.side_effect = key
                ctx.console_on.side_effect = refuse
                ctx.press_key.side_effect = refuse
                ctx.wait_for.side_effect = wait_for
                ctx.journal_character_rows.return_value = {"rows": rows, "saves": saves}
                ctx.menus.return_value = set()
                ctx.takes_input.return_value = True
                ctx.game_state.return_value = {"online": True}
                ctx.failure = TestFailure
                return ctx

            for rows, saves in (([], 0), (["0BADF00D"], 0), ([], 2)):
                with self.subTest(rows=rows, saves=saves):
                    ctx = make_ctx(rows, saves)
                    if rows or saves:
                        with self.assertRaisesRegex(TestFailure, "Journal Load still lists"):
                            with new_guest_visit(ctx) as guest:
                                loads_are_refused(guest)
                    else:
                        with new_guest_visit(ctx) as guest:
                            loads_are_refused(guest)
                        self.assertEqual(ctx.takes_input.call_count, 4)
                    self.assertFalse(ctx.cleanup_errors)
                    self.assertEqual(ctx.tap_key.call_count, 6)
                    self.assertFalse(ctx.session_ui("client")["open"])
                    ctx.journal_character_rows.assert_called_once_with("client")
                    for path in (checkpoint, target, quick_target):
                        self.assertFalse(path.exists())
                        self.assertFalse(path.with_suffix(".skse").exists())
                    self.assertEqual(quick.read_bytes(), b"qess")
                    self.assertEqual(quick.with_suffix(".skse").read_bytes(), b"qskse")

        # journal_character_rows closes the Journal whether its list or the way to it fails.
        for opening in ({"return_value": lambda _f: 0}, {"side_effect": TestFailure("no system tab")}):
            j_ctx = Mock()
            menus = iter([{"Journal Menu"}, set()])
            j_ctx.menus.side_effect = lambda _inst: next(menus, set())
            j_ctx.wait_for.side_effect = TestFailure("stuck")
            with patch.object(JoinActions, "open_journal_load", **opening), \
                 patch("coop_harness.actions.join.time.sleep"):
                with self.assertRaises(TestFailure):
                    JoinActions.journal_character_rows(j_ctx, "client")
            j_ctx.tap_key.assert_called_once_with("client", 0x01)

    def test_finishes_join_waits_for_fader_menu_to_clear(self):
        from coop_harness.actions.join import JoinActions
        ctx = Mock()
        ctx.host.read_status.return_value = dict(heartbeat("hosting", transfer=False), player_id=1)
        ctx.guest.read_status.side_effect = [dict(heartbeat(), menus=["HUD Menu", "Fader Menu"]), heartbeat()]
        ctx.player_record.return_value = {"key": KEPT["key"]}
        ctx.both_see_each_other.return_value = {"host": {21: [1, 2, 3]}, "client": {22: [4, 5, 6]}}
        ctx.world_sync_problems.return_value = []
        ctx.menus.side_effect = [{"HUD Menu", "Fader Menu"}, {"HUD Menu"}]
        waits = []

        def fake_wait(what, fn, timeout, *, explain=None):
            observations = [fn()]
            if not observations[-1]:
                observations.append(fn())
            self.assertTrue(observations[-1], what)
            waits.append((what, observations))
            return observations[-1]

        ctx.wait_for.side_effect = fake_wait
        JoinActions.finishes_join(ctx, "joins", attempt=("current", 2468))
        self.assertEqual(waits[0][1], [False, True])
        ctx.player_record.assert_called_once_with("client")
        self.assertIn("fade is over", waits[-1][0])
        self.assertEqual(waits[-1][1], [False, True])
        ctx.apply_pack_world_memcap.assert_called_once_with(_game=ctx.guest)


class PackDuoTests(unittest.TestCase):
    """Generic prepared-pack metadata (pack.json), INI merging, DLL overrides, and cgroup caps."""

    VALID_SHA = "a" * 64

    def test_load_pack_dir_reads_pack_json_and_resolves_by_name_or_path(self):
        from coop_harness import common
        with tempfile.TemporaryDirectory() as temp:
            packs = Path(temp) / "packs"
            pack_dir = packs / "sample"
            pack_dir.mkdir(parents=True)
            (pack_dir / "pack.json").write_text(json.dumps({
                "name": "Sample Pack",
                "managed": True,
                "source": "../steam",
                "documents": "docs",
                "local": "../local",
                "plugins_sha256": self.VALID_SHA.upper(),
                "skyrim_ini": {"General": {"uiReferencesArrayDefaultSize": "16"}},
                "skyrim_custom_ini": {"Archive": {"sResourceArchiveList": "Slim00.bsa"}},
                "winedlloverrides": ["d3dcompiler_47=n,b"],
                "memory_high": {"boot": "6G", "world": "2560M"},
            }))
            loaded = common._load_pack_dir(pack_dir)
            self.assertEqual(loaded["name"], "Sample Pack")
            self.assertRegex(loaded["slug"], r"^Sample-Pack-[0-9a-f]{8}$")
            self.assertTrue(loaded["managed"])
            self.assertEqual(loaded["plugins_sha256"], self.VALID_SHA)
            self.assertEqual(loaded["source"], (Path(temp) / "packs/steam").resolve())
            self.assertEqual(loaded["documents"], (pack_dir / "docs").resolve())
            self.assertEqual(loaded["local"], (Path(temp) / "packs/local").resolve())
            self.assertEqual(loaded["skyrim_custom_ini"], {"Archive": {"sResourceArchiveList": "Slim00.bsa"}})
            self.assertEqual(loaded["pin_env"], {"COOP_PACK": str(pack_dir.resolve())})

            pack_a = packs / "dir-a"
            pack_b = packs / "dir-b"
            pack_a.mkdir()
            pack_b.mkdir()
            (pack_a / "pack.json").write_text(json.dumps({"name": "Pack A"}))
            (pack_b / "pack.json").write_text(json.dumps({"name": "Pack-A"}))
            self.assertNotEqual(common._load_pack_dir(pack_a)["slug"], common._load_pack_dir(pack_b)["slug"])

            with patch.dict("os.environ", {"COOP_PACK": "1", "COOP_PACK_DIR": str(pack_dir)}):
                self.assertEqual(common._enabled_pack()["slug"], loaded["slug"])
            with patch.dict("os.environ", {"COOP_PACK": "sample", "COOP_PACK_DIR": str(packs / "other")}):
                self.assertEqual(common._enabled_pack()["game"], pack_dir.resolve())
            rel_cwd = pack_dir.parent
            old_cwd = Path.cwd()
            try:
                os.chdir(rel_cwd)
                with patch.dict("os.environ", {"COOP_PACK": "./sample"}):
                    resolved = common._enabled_pack()
                    self.assertEqual(resolved["game"], pack_dir.resolve())
                    self.assertEqual(resolved["slug"], loaded["slug"])
            finally:
                os.chdir(old_cwd)

    def test_pack_manifest_validation_sms_fallback_and_shallow_root(self):
        from coop_harness import common
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            bad = root / "bad"
            bad.mkdir()
            for payload in (
                ["not", "an", "object"],
                {"managed": "false"},
                {"winedlloverrides": "version=n,b"},
                {"plugins_sha256": "deadbeef"},
                {"skyrim_ini": ["bad"]},
                {"memory_high": {"boot": "-1G"}},
                {"memory_high": {"other": "1G"}},
            ):
                (bad / "pack.json").write_text(json.dumps(payload))
                with self.assertRaises(ValueError):
                    common._load_pack_dir(bad)

            empty_dir = root / "empty"
            empty_dir.mkdir()
            with self.assertRaises(ValueError):
                common.resolve_pack(str(empty_dir))

            fake_sms = json.dumps({
                "enabled": "GTS",
                "settings": {"game": str(empty_dir), "documents": str(root / "docs"), "local": str(root / "loc")},
            })
            with patch.dict("os.environ", {"COOP_PACK_DIR": str(empty_dir)}), \
                 patch.object(common.subprocess, "run", return_value=argparse.Namespace(stdout=fake_sms)):
                sms_pack = common.resolve_pack("1")
            self.assertEqual(sms_pack["name"], "GTS")
            self.assertEqual(sms_pack["pin_env"], {"COOP_PACK": "1", "COOP_PACK_DIR": ""})

        shallow = common._pack_hardlink_root(Path("/tmp/shallow"))
        self.assertEqual(shallow, Path("/tmp/skyrim-coop-duo/game-pack"))
        root_child = common._pack_hardlink_root(Path("/shallow"))
        self.assertEqual(root_child, common.TEST_HOME / "game-pack")

    @unittest.skipIf(WINDOWS, "Linux pack preparation and cgroup limits")
    def test_managed_pack_skips_link_tree_and_refreshes_prefix_and_acls(self):
        from coop_harness import runtime
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            pack_dir = root / "packs/sample"
            (pack_dir / "Data/SKSE/Plugins").mkdir(parents=True)
            (pack_dir / "d3dcompiler_47.dll").write_bytes(b"dll")
            (pack_dir / "Skyrim_Default.ini").write_text("[General]\n")
            (pack_dir / "Low.ini").write_text("[Display]\n")
            docs, local = root / "docs", root / "local"
            docs.mkdir()
            local.mkdir()
            (docs / "Skyrim.ini").write_text("[General]\nsLanguage=ENGLISH\n[Extra]\nOldKey=1\n")
            (docs / "SkyrimPrefs.ini").write_text("[Display]\n")
            plugins_bytes = b"*Mod.esp\n"
            (local / "Plugins.txt").write_bytes(plugins_bytes)
            sha = hashlib.sha256(plugins_bytes).hexdigest()
            pack_meta = {
                "name": "sample",
                "slug": "sample-12345678",
                "game": pack_dir,
                "source": root / "steam",
                "documents": docs,
                "local": local,
                "managed": True,
                "plugins_sha256": sha,
                "skyrim_ini": {"General": {"uiReferencesArrayDefaultSize": "16"}, "Extra": {"OverrideKey": "A"}},
                "skyrim_custom_ini": {"Archive": {"sResourceArchiveList": "Slim00.bsa"}},
                "winedlloverrides": ["version=n,b"],
                "memory_high": {"boot": "6G", "world": "2560M"},
            }
            session = Session()
            self.addCleanup(session.close)
            xaudio = patch.object(session, "install_native_xaudio")  # its own tests cover it
            xaudio.start()
            self.addCleanup(xaudio.stop)
            game = Game("", install=pack_dir, prefix=root / "pack-prefix-sample-host")
            (game.prefix / "pfx/drive_c/users/steamuser").mkdir(parents=True)
            session.games = (game, Game("client", install=pack_dir, prefix=root / "pack-prefix-sample-client"))
            session.host, session.guest = session.games
            sudo_ok = lambda *cmd: argparse.Namespace(returncode=0, stdout="", stderr="")
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "link_pack_tree") as link_mock, \
                 patch.object(session, "instance_users", return_value=["coop2"]), \
                 patch.object(session, "instance_user", return_value="coop2"), \
                 patch.object(session, "shown", return_value=True), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "enable_bundled_start"), \
                 patch.object(session, "sudo", side_effect=sudo_ok) as sudo_mock:
                session.ensure_duo_game()
                link_mock.assert_not_called()
                session.prepare_prefix(_game=game)
                env = session.game_env(_game=game)
                acl_targets = [call.args[-1] for call in sudo_mock.call_args_list if call.args and call.args[0] == "setfacl"]
                self.assertIn(str(game.my_games), acl_targets)
                self.assertIn(str(game.my_games.parent / "Skyrim.INI"), acl_targets)
            self.assertIn("OverrideKey=A", (game.my_games / "Skyrim.ini").read_text())
            self.assertIn("sResourceArchiveList=Slim00.bsa", (game.my_games / "SkyrimCustom.ini").read_text())

            # Source INI edit + removed override key + removed skyrim_custom_ini refreshes cleanly on reused prefix.
            (docs / "Skyrim.ini").write_text("[General]\nsLanguage=FRENCH\n")
            pack_meta["skyrim_ini"] = {"General": {"uiReferencesArrayDefaultSize": "16"}}
            pack_meta["skyrim_custom_ini"] = {}
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "instance_user", return_value=None), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "enable_bundled_start"):
                session.prepare_prefix(_game=game)
            ini_text = (game.my_games / "Skyrim.ini").read_text()
            self.assertIn("sLanguage=FRENCH", ini_text)
            self.assertNotIn("OverrideKey=A", ini_text)
            self.assertFalse((game.my_games / "SkyrimCustom.ini").exists())

            # Failed setfacl fails clearly, and non-pack skips Skyrim.INI creation.
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "instance_user", return_value="coop2"), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "sudo", return_value=argparse.Namespace(returncode=1, stdout="", stderr="denied")):
                with self.assertRaises(TestFailure):
                    session.prepare_prefix(_game=game)

            non_pack_game = Game("", install=pack_dir, prefix=root / "non-pack-host")
            (non_pack_game.prefix / "pfx/drive_c/users/steamuser").mkdir(parents=True)
            session.games = (non_pack_game, session.guest)
            session.host = non_pack_game
            with patch.multiple(runtime, PACK=None, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "instance_user", return_value="coop2"), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "enable_bundled_start"), \
                 patch.object(session, "sudo", side_effect=sudo_ok):
                session.prepare_prefix(_game=non_pack_game)
            self.assertFalse((non_pack_game.my_games.parent / "Skyrim.INI").exists())

            # plugins_sha256 rejects modified or missing Plugins.txt.
            (local / "Plugins.txt").write_text("*Changed.esp\n")
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"):
                with self.assertRaises(TestFailure):
                    session.ensure_duo_game()
            (local / "Plugins.txt").unlink()
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"):
                with self.assertRaises(TestFailure):
                    session.ensure_duo_game()

            overrides = env["WINEDLLOVERRIDES"].split(";")
            self.assertIn("version=n,b", overrides)
            self.assertIn("d3dcompiler_47=n,b", overrides)

    @unittest.skipIf(WINDOWS, "Linux pack preparation and cgroup limits")
    def test_pack_cgroup_lifecycle_and_transitions(self):
        from coop_harness import runtime
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            cg_root = root / "cgroup"
            cg_root.mkdir()
            (cg_root / "cgroup.subtree_control").write_text("memory\n")
            session = Session()
            self.addCleanup(session.close)
            game = Game("", install=root / "pack", prefix=root / "prefix-host")
            guest = Game("client", install=root / "pack", prefix=root / "prefix-client")
            session.games = (game, guest)
            session.host, session.guest = game, guest
            pack_meta = {"name": "sample", "slug": "sample-12345678", "memory_high": {"boot": "6G", "world": "2560M"}}

            removed = []
            with patch.multiple(runtime, PACK=pack_meta, CGROUP_ROOT=cg_root), \
                 patch.object(session, "sudo", return_value=argparse.Namespace(returncode=0, stdout="", stderr="")), \
                 patch.object(session, "_sudo_write", return_value=argparse.Namespace(returncode=1, stderr="perm")), \
                 patch.object(session, "_remove_pack_cgroup", side_effect=lambda _game=None: removed.append(_game)):
                self.assertIsNone(session._ensure_pack_cgroup("6G", _game=game))
                self.assertEqual(removed, [game])

            writes = []
            with patch.multiple(runtime, PACK=pack_meta, CGROUP_ROOT=cg_root), \
                 patch.object(session, "sudo", side_effect=lambda *cmd: (cg_root / "sample-12345678-host").mkdir(exist_ok=True) or argparse.Namespace(returncode=0, stdout="", stderr="")), \
                 patch.object(session, "_sudo_write", side_effect=lambda path, text: writes.append((path.name, text.strip())) or argparse.Namespace(returncode=0, stderr="")), \
                 patch.object(session, "wait_for", side_effect=[{"pid": 1}, True]), \
                 patch.object(session, "run_console"):
                cg_path = session._ensure_pack_cgroup("6G", _game=game)
                self.assertIsNotNone(cg_path)
                session.await_launch(argparse.Namespace(cell="QASmoke", save="", boot_timeout=1, world_timeout=1), Mock(), _game=game)
            self.assertEqual(writes[0], ("memory.high", str(6 * (1 << 30))))
            self.assertEqual(writes[1], ("memory.high", str(2560 * (1 << 20))))

            # finishes_join lowers guest memory.high only after the admitted player is ready.
            def ready(what, predicate, timeout, *, explain=None):
                cap.assert_not_called()
                result = predicate()
                self.assertTrue(result, what)
                return result

            with patch.object(session, "apply_pack_world_memcap") as cap, \
                 patch.object(session, "wait_for", side_effect=ready), \
                 patch.object(game, "read_status", return_value=dict(heartbeat("hosting", transfer=False), player_id=1)), \
                 patch.object(guest, "read_status", return_value=heartbeat()), \
                 patch.object(session, "player_record", return_value={"key": KEPT["key"]}) as record, \
                 patch.object(session, "both_see_each_other", return_value={"host": {21: [1, 2, 3]}, "client": {22: [4, 5, 6]}}), \
                 patch.object(session, "menus", return_value={"HUD Menu"}), \
                 patch.object(session, "world_sync_problems", return_value=[]):
                session.finishes_join("saved world")
                record.assert_called_once_with("client")
                cap.assert_called_once_with(_game=guest)

            # start_game wrapper warns on failed cgroup.procs write and still execs Skyrim launcher.
            shim_dir = root / "bin"
            shim_dir.mkdir()
            sudo_shim = shim_dir / "sudo"
            sudo_shim.write_text("#!/usr/bin/env bash\nexit 1\n")
            sudo_shim.chmod(0o755)
            fake_cmd = [str(root / "run-ok")]
            (root / "run-ok").write_text("#!/usr/bin/env bash\necho started-ok\n")
            (root / "run-ok").chmod(0o755)
            (root / "runs").mkdir()
            captured = {}

            def fake_popen(cmd, **kwargs):
                captured["cmd"] = cmd
                if stdout := kwargs.get("stdout"):
                    stdout.close()
                return Mock()

            with patch.multiple(runtime, PACK=pack_meta, CGROUP_ROOT=cg_root, PROTON=root, ROOT=root), \
                 patch.object(session, "ensure_user_steam"), \
                 patch.object(session, "instance_user", return_value=None), \
                 patch.object(session, "as_instance_user", return_value=fake_cmd), \
                 patch.object(session, "game_env", return_value=dict(os.environ)), \
                 patch.object(session, "_ensure_pack_cgroup", return_value=cg_root / "sample-12345678-host"), \
                 patch.object(runtime.subprocess, "Popen", side_effect=fake_popen):
                session.start_game(root / "runs", _game=game)
            res = subprocess.run(captured["cmd"], env={**os.environ, "PATH": f"{shim_dir}:{os.environ['PATH']}"}, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0)
            self.assertIn("started-ok", res.stdout)
            self.assertIn("warning: could not attach", res.stderr)

            # stop_game cleans up cgroup.
            with patch.multiple(runtime, PACK=pack_meta), \
                 patch.object(session, "prefix_processes", return_value=[]), \
                 patch.object(session, "_remove_pack_cgroup") as rm_cg:
                self.assertTrue(session.stop_game(_game=game))
                rm_cg.assert_called_once_with(_game=game)

    def test_duo_lock_pins_pack_and_mcp_switch_failures_keep_env(self):
        from coop_harness import mcp_tools
        from coop_harness.actions import repro

        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = None
        pin = {"COOP_PACK": "/tmp/canonical-pack"}
        with patch.object(repro, "PACK", {"pin_env": pin}):
            lock = session.duo_lock("worker")
        if lock is not None:
            self.assertIn("COOP_PACK=/tmp/canonical-pack", lock.stop_command)

        # Invalid pack returns tool failure and preserves os.environ.
        with tempfile.TemporaryDirectory() as temp:
            pack_dir = Path(temp) / "gts"
            pack_dir.mkdir()
            (pack_dir / "pack.json").write_text(json.dumps({"name": "gts"}))
            fake_session = MagicMock(REPRO_RECORDING=None)
            fake_session.games = [argparse.Namespace(name="", read_status=lambda: None), argparse.Namespace(name="client", read_status=lambda: None)]
            fake_session.duo_lock.return_value = None
            with patch.dict("os.environ", {"COOP_PACK": "0", "COOP_PACK_DIR": ""}), \
                 patch.object(mcp_tools, "PACK", None), \
                 patch.object(mcp_tools, "session", fake_session), \
                 patch.object(mcp_tools, "duo", {"process": None, "log": None, "pending_world_cap": False}):
                bad_res = mcp_tools.TOOLS["duo_start"](pack="missing-pack-xyz")
                self.assertFalse(bad_res["ok"])
                self.assertIn("not found", bad_res["failure"])
                self.assertEqual(os.environ.get("COOP_PACK"), "0")

                # pack="0" matches non-pack directly without reloading.
                booting = Mock()
                booting.poll.return_value = None
                with patch.object(mcp_tools, "duo", {"process": booting, "log": None, "pending_world_cap": False}):
                    ok_res = mcp_tools.TOOLS["duo_start"](pack="0")
                self.assertTrue(ok_res["ok"])

                # Failed reload_harness restores original COOP_PACK / COOP_PACK_DIR.
                fake_server = argparse.Namespace(reload_harness=Mock(side_effect=RuntimeError("boom")))
                target = mcp_tools._resolve_pack_target(str(pack_dir))
                with patch.dict("sys.modules", {"__main__": fake_server}), \
                     patch.object(mcp_tools, "shared", {"session": fake_session, "_orig_pack_dir": ""}):
                    with self.assertRaises(TestFailure):
                        mcp_tools._switch_pack(target)
                self.assertEqual(os.environ.get("COOP_PACK"), "0")
                self.assertEqual(os.environ.get("COOP_PACK_DIR"), "")

                # _maybe_apply_world_memcap applies world cap once when world_ready becomes True.
                fake_session.host.read_status.return_value = {"session": {"world_ready": True}}
                duo_state = {"process": None, "log": None, "pending_world_cap": True}
                with patch.object(mcp_tools, "duo", duo_state):
                    mcp_tools._maybe_apply_world_memcap()
                    self.assertFalse(duo_state["pending_world_cap"])
                    fake_session.apply_pack_world_memcap.assert_called_once_with(_game=fake_session.host)

    def test_parse_cgroup_size(self):
        from coop_harness.runtime import parse_cgroup_size
        self.assertEqual(parse_cgroup_size("6G"), 6 * (1 << 30))
        self.assertEqual(parse_cgroup_size("2560M"), 2560 * (1 << 20))
        self.assertEqual(parse_cgroup_size("1024K"), 1024 * (1 << 10))
        self.assertEqual(parse_cgroup_size(4096), 4096)
        self.assertEqual(parse_cgroup_size("max"), "max")
        for bad in ("", "-1M", "10X", True, "nan", "0"):
            with self.assertRaises(ValueError):
                parse_cgroup_size(bad)

    def test_world_change_closes_open_door_and_waits_for_events(self):
        session = Session()
        self.addCleanup(session.close)
        ref = 0x200CAAC
        host_ref = {"base": 0x2C155, "type": "DOOR", "position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0],
                    "scale": 1.0, "open_state": 1, "lock": {"locked": False, "level": 25}}
        guest_ref = dict(host_ref, lock=dict(host_ref["lock"]))
        event_calls = {"client": 0}
        console_log = []

        session.pick_reference = lambda refs, *pick: ref
        session.engine_events = lambda game, since=0: ([], 10 if since == 0 else since)
        def world_state(game, refs=None):
            return {ref: dict(host_ref if game == "" else guest_ref)}
        def object_command(game, req):
            console_log.append((game, req))
            if req.get("cmd") == "door_open":
                (host_ref if game == "" else guest_ref)["open_state"] = 1 if req.get("open") else 3
        def console_on(game, line):
            console_log.append((game, line))
            if ".lock " in line:
                host_ref["lock"] = {"locked": True, "level": 25}
                guest_ref["lock"] = {"locked": True, "level": 25}
            elif line.endswith(".unlock"):
                host_ref["lock"] = {"locked": False, "level": 25}
                guest_ref["lock"] = {"locked": False, "level": 25}
        def object_events(game, since, obj):
            if game == "":
                return ["lock_changed", "open"]
            event_calls["client"] += 1
            return ["lock_changed"] if event_calls["client"] == 1 else ["lock_changed", "open"]
        def wait_for(desc, pred, timeout=5):
            for _ in range(10):
                if res := pred():
                    return res
            raise TestFailure(desc)

        session.world_state = world_state
        session.object_command = object_command
        session.console_on = console_on
        session.at_rest = lambda game, obj, timeout=5: console_log.append(("at_rest", game, obj))
        session.object_events = object_events
        session.wait_for = wait_for

        diffs = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertEqual(diffs, {})
        self.assertEqual(console_log[:4], [("at_rest", "", ref),
                                           ("at_rest", "client", ref),
                                           ("", {"cmd": "door_open", "object": ref, "open": False}),
                                           ("client", {"cmd": "door_open", "object": ref, "open": False})])
        self.assertEqual(console_log[-2:], [("", {"cmd": "door_open", "object": ref, "open": True, "snap": False}),
                                            ("client", {"cmd": "door_open", "object": ref, "open": True, "snap": False})])
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))
        self.assertGreaterEqual(event_calls["client"], 2)

        # If either door never stops swinging before staging, fail that change with "stage" without issuing door_open.
        console_log.clear()
        orig_at_rest = session.at_rest
        session.at_rest = Mock(side_effect=TestFailure("[client] door swinging"))
        swinging = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("stage", swinging)
        self.assertEqual(console_log, [])
        session.at_rest = orig_at_rest

        # If staging fails on the guest, the failure still surfaces AND both games reopen in cleanup.
        console_log.clear()
        orig_object_command = object_command
        def failing_close(game, req):
            console_log.append((game, req))
            if req.get("cmd") == "door_open" and req.get("open") is False and game == "":
                host_ref["open_state"] = 3
            elif req.get("cmd") == "door_open" and req.get("open") is True:
                (host_ref if game == "" else guest_ref)["open_state"] = 1
        session.object_command = failing_close
        stage_failed = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("stage", stage_failed)
        self.assertEqual(console_log[-2:], [("", {"cmd": "door_open", "object": ref, "open": True, "snap": False}),
                                            ("client", {"cmd": "door_open", "object": ref, "open": True, "snap": False})])
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))

        # A host close timeout also reports "stage" and still reopens both doors without aborting.
        session.object_command = lambda game, req: (
            console_log.append((game, req)) or
            ((host_ref if game == "" else guest_ref).__setitem__("open_state", 1) if req.get("open") is True else None)
        )
        host_timeout = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("stage", host_timeout)
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))

        # If neither game reopens in cleanup, cleanup still reports "restore open" even when both doors match closed.
        def stuck_closed(game, req):
            console_log.append((game, req))
            if req.get("cmd") == "door_open" and not req.get("open"):
                (host_ref if game == "" else guest_ref)["open_state"] = 3
        session.object_command = stuck_closed
        unrestored = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("restore open", unrestored)
        host_ref["open_state"] = guest_ref["open_state"] = 1
        session.object_command = orig_object_command

        # Still fails loudly if events never match.
        session.object_events = lambda game, since, obj: ["lock_changed"] if game == "" else []
        loud = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("events", loud)
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))

    def test_wait_cell_startup_animations_polls_buttons_to_ready(self):
        session = Session()
        self.addCleanup(session.close)
        closed_hex = ActiveStatesTests.saved((("DweButton01", "Closed"),), header=0)
        ready_hex = ActiveStatesTests.saved((("DweButton01", "Ready"),), header=0)
        world_polls = {"": 0, "client": 0}
        polls = {"": 0, "client": 0}
        def world_state(game):
            world_polls[game] += 1
            plates = session.QASMOKE_COVER_PLATES[1:] if game == "" and world_polls[""] == 1 else session.QASMOKE_COVER_PLATES
            refs = {
                ref: {"base": 0x1BA5A, "has_3d": not (game == "" and world_polls[""] == 2 and ref == 0x0402A1B8)}
                for ref in plates
            }
            refs[0x32AE8] = {"base": 0x12345, "has_3d": True}
            return refs
        session.world_state = world_state
        def rpc_for(name):
            def rpc(req):
                if req.get("cmd") != "graph_state":
                    return {}
                polls[name] += 1
                # First Ready-eligible poll returns Closed on host; subsequent polls return Ready on both games.
                if name == "" and polls[name] == 1:
                    return {"ok": True, "state": closed_hex}
                return {"ok": True, "state": ready_hex}
            return rpc
        session.host.rpc = rpc_for("")
        session.guest.rpc = rpc_for("client")
        def wait_for(desc, pred, timeout, launcher=None, *, explain=None, _game=None):
            for _ in range(5):
                if pred():
                    return True
            raise TestFailure(desc)
        session.wait_for = wait_for

        session.wait_cell_startup_animations()
        self.assertEqual(world_polls[""], 4)  # missing plate + no_3d + Closed + Ready
        self.assertEqual(polls[""], 8)        # 1 Closed + 7 Ready
        self.assertEqual(polls["client"], 7)

    def test_command_duo_waits_for_qasmoke_plates_only_without_pack(self):
        class StopBeforeSession(Exception):
            pass

        def run_with_pack(pack):
            session = Session()
            self.addCleanup(session.close)
            session.check_prerequisites = Mock()
            session.start_launch = Mock(return_value="launcher")
            session.await_launch = Mock()
            session.wait_cell_startup_animations = Mock()
            session.start_session = Mock(side_effect=StopBeforeSession())
            session.collect_logs = Mock()
            args = argparse.Namespace(save=None, cell="QASmoke", keep_running=True, run_dir=Path("/tmp"))
            with patch("coop_harness.commands.PACK", pack), tempfile.TemporaryDirectory() as folder:
                session.host.control = session.host.install = Path(folder)
                with self.assertRaises(StopBeforeSession):
                    session.command_duo(args)
            return session.wait_cell_startup_animations.call_count

        self.assertEqual(run_with_pack(None), 1)
        self.assertEqual(run_with_pack({"name": "pack"}), 0)

    def test_hold_respawn_cleans_up_wolf_if_setup_fails(self):
        session = Session()
        self.addCleanup(session.close)
        commands = []
        session.client_on_host = lambda: 0xFF300
        session.player_command = lambda game, req: {"level": 0}
        session.spawn_host_npc = lambda base: (0xFF500, 12, 0xFF600)
        session.console_on = lambda game, cmd: commands.append((game, cmd))
        session.host_world = lambda npc: {}
        session.wait_for = Mock(side_effect=TestFailure("the wolf never targeted"))

        with self.assertRaises(TestFailure):
            session.hold_respawn(standing="client")

        self.assertEqual(commands, [
            ("", "player.setav invisibility 1"),
            ("", "FF500.stopcombat"),
            ("", "FF500.startcombat FF300"),
            ("", "FF500.disable"),
            ("", "FF500.markfordelete"),
            ("", "player.stopcombat"),
            ("", "player.setav invisibility 0"),
        ])

    def test_spawn_host_npc_cleans_up_npc_if_setup_fails(self):
        session = Session()
        self.addCleanup(session.close)
        commands = []
        actors_seq = iter([
            {},
            {
                str(0x000A2C94): {"identity": {"base": 0x000A2C8E}},   # unrelated placed NPC (< CREATED_ID)
                str(0xFF000100): {"identity": {"base": 0x000A2C8E}},   # unrelated dynamic spawn (wrong static base)
                str(0xFF000200): {"identity": {"base": 0xFF000999}},   # unrelated temporary-base actor
            },
            {
                str(0x000A2C94): {"identity": {"base": 0x000A2C8E}},
                str(0xFF000100): {"identity": {"base": 0x000A2C8E}},
                str(0xFF000200): {"identity": {"base": 0xFF000999}},
                str(0xFF000500): {"identity": {"base": 0x00023ABE}},   # created spawn matching requested base
            },
        ])
        last_actors = {}
        def local_player(game):
            nonlocal last_actors
            last_actors = next(actors_seq, last_actors)
            return {"local_actors": last_actors}
        session.local_player = local_player
        session.player_command = lambda game, req: {
            0xFF000200: {"original": 0x00099999, "forms": []},
            0xFF000600: {"original": 0x0003DF17, "forms": []},
        }.get(req.get("actor"), {}) if req.get("cmd") == "npc_templates" else {}
        session.console_on = lambda game, cmd: commands.append((game, cmd))
        def wait_for(desc, pred, timeout=5):
            if "new NPC loaded" in desc:
                for _ in range(5):
                    if matched := pred():
                        return matched
            raise TestFailure(desc)
        session.wait_for = wait_for

        with self.assertRaises(TestFailure):
            session.spawn_host_npc("00023ABE")

        self.assertEqual(commands, [
            ("", "player.placeatme 00023ABE 1"),
            ("", "FF000500.disable"),
            ("", "FF000500.markfordelete"),
        ])

        commands.clear()
        actors_seq = iter([
            {},
            {str(0xFF000200): {"identity": {"base": 0xFF000999}}, str(0xFF000600): {"identity": {"base": 0xFF000AAA}}},
        ])
        with self.assertRaises(TestFailure):
            session.spawn_host_npc("0003DF17")

        self.assertEqual(commands, [
            ("", "player.placeatme 0003DF17 1"),
            ("", "FF000600.disable"),
            ("", "FF000600.markfordelete"),
        ])


if __name__ == "__main__":
    unittest.main()
