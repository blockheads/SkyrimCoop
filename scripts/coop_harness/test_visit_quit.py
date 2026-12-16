"""Terminal menu input and survivor observations, without starting Skyrim."""
import sys
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, call, patch

from .common import ACTIVATE_KEY, ESCAPE_KEY
from .errors import TestFailure
from .registry import Registry
from .actions import quit, visit_quit
from .session import Session
from .test_lock_orders import status


def poll(label, predicate, timeout, **kwargs):
    for _ in range(5):
        if result := predicate():
            return result
    raise TestFailure(label)


def playing(guest):
    return dict(ok=True, player_id=2 if guest else 1, player=dict(has_3d=True), menus=["HUD Menu"],
                session=dict(request="visit join 42" if guest else "host", port=42, state="ready", active=True,
                             world=8, world_ready=True, transfer=guest),
                game=dict(players=[dict(name="Sam" if guest else "Rin", host=guest)],
                          join=dict(state="joined" if guest else "hosting", visible=False)),
                line=dict(online=True, sent=311, received=542, connections=[dict(player_id=1 if guest else 2)]))


class VisitQuit(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch.object(Session, "crash_logs", return_value=[]))
        stack.enter_context(patch.object(visit_quit, "WINDOWS", False))
        ctx = self.ctx = Session()
        stack.callback(ctx.close)
        for game in ctx.games:
            game.my_games = Path(stack.enter_context(tempfile.TemporaryDirectory()))
            game.rpc = Mock()
        ctx.game_process = Mock(side_effect={"guest": 33, "host": 11}.__getitem__)
        ctx.game_exited = Mock(side_effect=[False, True])
        ctx.wait_for = poll
        ctx.menus = Mock(return_value={"HUD Menu"})
        ctx.takes_input = Mock(return_value=True)
        ctx.held_a_frame = Mock()
        ctx.tap_key = Mock()
        ctx.menu_var = Mock(side_effect=[1, 1, 9])
        stack.enter_context(patch.object(quit, "open_quit_panel"))
        stack.enter_context(patch.object(quit, "move_quit_cursor"))
        ctx.system_chat = Mock(side_effect=[["joined"], ["joined", "Rin left the party."]])
        ctx.log_mark = Mock(return_value=71)
        ctx.ui_element = Mock(return_value=dict(shown=True, text="Lost connection to the host."))
        self.confirmed = dict(ok=True, harness=dict(route="input", staging=False))
        self.guest = playing(True)
        self.host = playing(False)
        self.alone = dict(self.host, game=dict(self.host["game"], players=[]),
                          line=dict(self.host["line"], connections=[]))
        self.ended = dict(ok=True, player_id=0, player=dict(has_3d=True), menus=["HUD Menu"],
                          session=dict(self.guest["session"], state="disconnected", active=False, world=0, transfer=False),
                          game=dict(players=[], join=dict(visible=True, state="ended", reason="lost_connection",
                                                         message="Lost connection to the host.")),
                          line=dict(online=False, connections=[]))
        self.original = dict(name="Rin", level=9, gold=99, base="solo", base_bytes=50, race=3, skills="own",
                             globals=3, perks=[], spells=[], worn=4, favorites=0)
        self.retired = dict(ok=True, remaining=[], left_frame=0, frames=200)

    def guest_quit(self, reply):
        self.ctx.guest.rpc.side_effect = [self.guest, self.guest, self.confirmed, reply]
        self.ctx.host.rpc.side_effect = [self.host, self.copy(2), self.host, None, self.host, self.alone, self.retired]
        visit_quit.run(self.ctx, "guest", {"guest": self.original})

    @staticmethod
    def copy(seat):
        return dict(ok=True, actors=[dict(subject=(1 << 32) | seat, mode="copy", ready=True,
                                          form=0xFF000022, handle=18)])

    def test_guest_quit_confirms_input_once_and_checks_only_the_surviving_host(self):
        self.guest_quit(self.confirmed)
        self.ctx.tap_key.assert_called_once_with("guest", ACTIVATE_KEY)
        self.assertEqual(self.ctx.guest.rpc.call_args_list[-2:], [
            call(dict(cmd="mouse", button=0, down=True)), call(dict(cmd="mouse", button=0, down=False))])
        self.assertEqual(self.ctx.game_exited.call_args_list, [call("guest", 33)] * 2)
        self.ctx.host.rpc.assert_called_with(dict(cmd="retirement", forms=[0xFF000022], handles={str(0xFF000022): 18}))

    def test_host_quit_requires_restored_solo_and_the_rendered_reason_before_dismissal(self):
        self.ctx.host.rpc.side_effect = [self.host, self.host, self.confirmed, self.confirmed]
        hidden = dict(self.ended, game=dict(self.ended["game"], join=dict(self.ended["game"]["join"], visible=False)))
        self.ctx.guest.rpc.side_effect = [
            self.guest, self.copy(1), self.guest, None, dict(self.ended, menus=["Loading Menu"]), self.ended,
            hidden, dict(ok=True, lines=[dict(seq=71, text="Local session closed: Lost connection to the host.")]),
            dict(self.original, ok=True, installed=False), dict(ok=True, player=0, characters=[]), self.retired]
        visit_quit.run(self.ctx, "host", {"guest": self.original})
        self.ctx.ui_element.assert_any_call("guest", "join-message")
        self.ctx.tap_key.assert_called_with("guest", ESCAPE_KEY)
        self.ctx.game_exited.assert_called_with("host", 11)
        self.assertEqual(self.ctx.host.rpc.call_count, 4)

    def test_host_needs_a_new_departure_line_and_the_same_world(self):
        self.ctx.host.rpc.return_value = dict(self.alone, session=dict(self.alone["session"], world=9))
        with self.assertRaisesRegex(TestFailure, "still hosting"):
            visit_quit.host_continues(self.ctx, self.host, [])
        self.ctx.system_chat.assert_not_called()
        self.ctx.host.rpc.return_value = self.alone
        old = ["Rin left the party."]
        self.ctx.system_chat = Mock(return_value=old)
        with self.assertRaisesRegex(TestFailure, "chat shows"):
            visit_quit.host_continues(self.ctx, self.host, old)

    def test_guest_needs_the_lost_connection_notice_in_the_panel_and_on_screen(self):
        wrong = dict(self.ended["game"]["join"], reason="transfer_failed")
        self.ctx.guest.rpc.return_value = dict(self.ended, game=dict(players=[], join=wrong))
        with self.assertRaisesRegex(TestFailure, "lost host"):
            visit_quit.guest_returns(self.ctx, self.guest, self.original)
        self.ctx.guest.rpc.return_value = self.ended
        self.ctx.ui_element.return_value = dict(shown=True, text="Something else")
        with self.assertRaisesRegex(TestFailure, "Lost connection"):
            visit_quit.guest_returns(self.ctx, self.guest, self.original)
        self.ctx.tap_key.assert_not_called()

    def test_no_acknowledgement_or_staged_confirmation_cannot_prove_quit(self):
        for reply in (None, {}, dict(ok=False), dict(ok=True, harness=dict(route="control", staging=True))):
            with self.subTest(reply=reply), self.assertRaisesRegex(TestFailure, "confirmation"):
                self.ctx.menu_var.side_effect = [1, 1, 9]
                self.ctx.system_chat.return_value = []
                self.ctx.system_chat.side_effect = None
                self.guest_quit(reply)
        self.ctx.game_exited.assert_not_called()

    def test_changed_visit_cannot_confirm_desktop(self):
        self.ctx.host.rpc.side_effect = [self.host, self.copy(2), self.host]
        self.ctx.guest.rpc.side_effect = [self.guest, dict(self.guest, session=dict(self.guest["session"], request="next"))]
        with self.assertRaisesRegex(TestFailure, "visit"):
            visit_quit.run(self.ctx, "guest", {"guest": self.original})
        self.ctx.game_exited.assert_not_called()

    def test_quit_list_without_a_desktop_prompt_never_gets_the_click(self):
        self.ctx.menu_var.side_effect = [1, 1] + [8] * 5
        with self.assertRaisesRegex(TestFailure, "desktop quit confirmation"):
            self.guest_quit(self.confirmed)
        self.ctx.guest.rpc.assert_called_once_with(dict(cmd="status"))
        self.ctx.game_exited.assert_not_called()

    def test_a_stuck_exit_never_repeats_the_click_or_stops_a_game(self):
        self.ctx.stop_game = Mock()
        self.ctx.game_exited = Mock(return_value=False)
        with self.assertRaisesRegex(TestFailure, "exits"):
            self.guest_quit(self.confirmed)
        self.assertEqual(self.ctx.guest.rpc.call_count, 4)
        self.ctx.stop_game.assert_not_called()

    def test_windows_exit_code_checked_and_handle_closed_even_on_failure(self):
        api = Mock(SYNCHRONIZE=0x100000, WAIT_OBJECT_0=0)
        api.WaitForSingleObject.side_effect = [258, 0]
        api.GetExitCodeProcess.return_value = 0xC0000005
        with patch.dict(sys.modules, {"_winapi": api}), patch.object(visit_quit, "WINDOWS", True), \
                self.assertRaisesRegex(TestFailure, "C0000005"):
            self.guest_quit(self.confirmed)
        self.assertEqual(api.WaitForSingleObject.call_args_list, [call(api.OpenProcess.return_value, 0)] * 2)
        api.CloseHandle.assert_called_once_with(api.OpenProcess.return_value)

    def test_unclassified_crash_file_blocks_success(self):
        folder = self.ctx.guest.my_games / "SKSE"
        folder.mkdir()
        self.ctx.game_exited.side_effect = lambda *_: (folder / "crash-new.log").touch() or True
        with self.assertRaisesRegex(TestFailure, "crash-new"):
            self.guest_quit(self.confirmed)

    def test_quit_runs_only_after_a_successful_explicit_flow_and_both_copy_checks(self):
        ctx = self.ctx
        ctx.registry = Registry()
        steps = Mock()
        ctx.registry.add("guest-brings-character-into-hosts-world", ["session"], steps.enter, fixture="loaded")
        ctx.registry.add("solo-save", ["save"], steps.solo, fixture="loaded")
        for game in ctx.games:
            game.control = game.my_games
            game.read_status = Mock(return_value=status())
        ctx.new_run_dir = Mock(return_value=ctx.host.my_games)
        ctx.record_flow_history = Mock()
        ctx.collect_logs = steps.logs
        ctx.trail_marks = ctx.failure_digest = Mock()
        ctx.check_copy_waits = steps.counters
        args = SimpleNamespace(names=["guest-brings-character-into-hosts-world"], tag=None, hold=0, repeat=1, quit_to_desktop="guest")
        with patch.object(visit_quit, "run", steps.quit):
            ctx.command_scenario(args)
            self.assertEqual(steps.method_calls, [call.enter(ctx), call.counters({"": status(), "client": status()}),
                                                 call.quit(ctx, "guest", steps.enter.return_value),
                                                 call.counters({"": status()}),
                                                 call.logs(ctx.host.my_games, _game=ctx.host),
                                                 call.logs(ctx.host.my_games, _game=ctx.guest)])
            steps.reset_mock()
            steps.counters.side_effect = TestFailure("late copy")
            with self.assertRaisesRegex(TestFailure, "late copy"):
                ctx.command_scenario(args)
            args.names = ["solo-save"]
            with self.assertRaisesRegex(TestFailure, "quit-to-desktop"):
                ctx.command_scenario(args)
            steps.quit.assert_not_called()
            steps.solo.assert_not_called()
