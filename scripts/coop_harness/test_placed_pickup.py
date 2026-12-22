"""The placed pickup from launch to proof on both games."""
import argparse
import contextlib
import hashlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

from coop_harness import Session
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.checks import Missing, pickup as pickup_checks
from coop_harness.actions import pickup
from coop_harness.test_lock_orders import status as lock_status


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

    def test_copy_display_checks_both_games_last_status(self):
        from coop_harness.actions.routes import PartyTrip
        ctx, fine = self.ctx, dict(unverified_callers=0, copy_waits=dict(timeouts=0, count=1))
        for game in ctx.games:
            game.rpc = Mock(return_value=dict(ok=True))
        for wrong, error, problem in (
                (dict(copy_waits=dict(timeouts=1)), TestFailure, "revealed 1 late.*one no longer in the log"),
                (dict(copy_waits=None), Inconclusive, "missing final copy counters"),
                (dict(unverified_callers=1), TestFailure, "unverified_callers"),
                *((dict(unverified_callers=value), Inconclusive, "unverified_callers") for value in (None, False, "0", -1))):
            for name in ("", "client"):
                with self.subTest(wrong=wrong, game=name), self.assertRaisesRegex(error, problem):
                    ctx.check_copy_waits({"": fine, "client": fine, name: dict(fine, **wrong)}, [])
        ctx.check_copy_waits({"": fine, "client": fine}, notes := [])
        self.assertEqual(notes, [])
        # Each late copy is read from that game's log; the loads from both; only the guest can show a stopped host.
        ctx.game_stalled = Mock(return_value=contextlib.nullcontext())
        ctx.player_copy = Mock(return_value=0xFF000BAB)
        with patch("coop_harness.actions.routes.time.time_ns", side_effect=[10_000_000_000, 12_000_000_000]), \
                PartyTrip(ctx).host_stalled():
            pass
        ctx.game_stalled.assert_called_once_with("host")
        ctx.player_copy.assert_called_once_with("guest")
        lines = {"": [dict(time_ms=20_000, text="Named 0 of the image's 93 created references in 1.15 ms")],
                 "client": [dict(time_ms=11_000, text="Showing copy FF000BAB after 1 s waiting for pose"),
                            dict(time_ms=21_500, text="Showing copy FF000DDA after 1 s waiting for position")]}
        for game in ctx.games:
            game.rpc = Mock(return_value=dict(ok=True, lines=lines[game.name]))
        ctx.check_copy_waits({"": fine, "client": dict(fine, copy_waits=dict(timeouts=2))}, notes)
        self.assertRegex(" | ".join(notes), "stopped host's copy FF000BAB .*-1000 ms from resume.* | .*after a load.*FF000DDA")
        ctx.guest.rpc.return_value, ctx.host.rpc.return_value = dict(ok=True), dict(ok=True, lines=lines["client"][:1])
        with self.assertRaisesRegex(TestFailure, "host revealed 1 late.*FF000BAB after pose"):
            ctx.check_copy_waits({"": dict(fine, copy_waits=dict(timeouts=1)), "client": fine}, [])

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
            with self.subTest(status=bad), self.assertRaises(Inconclusive):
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

        def passes(problems, *args):
            try:
                return not problems(*args)
            except Missing:
                return False

        self.assertTrue(passes(pickup_checks.available_problems, before, 20))
        self.assertTrue(passes(pickup_checks.taken_problems, before, after, "guest", 20))
        for who in before:
            for change in (dict(held=True), dict(native_present=None), dict(native_present=False),
                           dict(native_item=9), dict(native_quantity=19), dict(expected_base=6),
                           dict(carried=None), dict(carried_base=None), dict(known=True, present=False)):
                with self.subTest(who=who, before=change):
                    self.assertFalse(passes(pickup_checks.available_problems, {**before, who: {**before[who], **change}}, 20))
            for change in (dict(known=False), dict(present=True), dict(native_present=None), dict(native_present=True),
                           dict(held=True), dict(item=9), dict(quantity=1), dict(expected=None), dict(carried=None),
                           dict(carried_base=None), dict(carried_base=after[who]["carried_base"] + 1)):
                with self.subTest(who=who, after=change):
                    self.assertFalse(passes(pickup_checks.taken_problems, before, {**after, who: {**after[who], **change}}, "guest", 20))
        self.assertFalse(passes(pickup_checks.taken_problems, before, dict(host=self.gone, guest=self.gone), "guest", 20))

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
        starts = Mock(side_effect=lambda args, run_dir, *, _game: ctx.pending_launches.update(
            {_game.name: dict(args=args, launcher=Mock())}))
        with patch.multiple(ctx, check_prerequisites=Mock(), start_launch=starts, collect_logs=Mock(),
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
