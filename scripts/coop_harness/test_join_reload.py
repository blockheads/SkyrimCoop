"""Observe real Journal transitions and party reloads without launching Skyrim."""
import unittest
from pathlib import Path
from unittest.mock import Mock, call

from .actions.join import JoinActions, _close_journal, _save_sync
from .common import ESCAPE_KEY, FLAMES, JOURNAL_SYSTEM, QUICKLOAD_KEY, TAB_KEY, UNRELENTING_FORCE


def observe(label, predicate, timeout, **kwargs):
    for _ in range(8):
        if result := predicate():
            return result
    raise AssertionError(label)


class JournalExit(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=AssertionError)
        self.ctx.wait_for.side_effect = observe

    def test_each_key_waits_for_a_page_change_or_the_journal_to_close(self):
        ctx = self.ctx
        pages = iter([17, 17, None, 1, 1, 1, 0, 0])
        ctx.menu_var.side_effect = lambda *args: next(pages)
        ctx.menus.side_effect = lambda who: set() if ctx.tap_key.call_count == 3 else {"Journal Menu"}
        ctx.takes_input.side_effect = [False, True]

        _close_journal(ctx, "client")

        self.assertEqual(ctx.tap_key.call_args_list, [call("client", ESCAPE_KEY), call("client", ESCAPE_KEY),
                                                      call("client", TAB_KEY)])
        ctx.menu_var.assert_called_with("client", "Journal Menu", JOURNAL_SYSTEM + "iCurrentState")
        self.assertEqual(ctx.takes_input.call_count, 2)
        ctx.player_command.assert_not_called()

    def test_stuck_list_does_not_get_repeated_keys(self):
        ctx = self.ctx
        ctx.menus.return_value = {"Journal Menu"}
        ctx.menu_var.return_value = 1
        with self.assertRaisesRegex(AssertionError, "backs out"):
            _close_journal(ctx, "")
        ctx.tap_key.assert_called_once_with("", ESCAPE_KEY)

    def test_an_already_closed_journal_gets_no_key(self):
        self.ctx.menus.return_value = {"HUD Menu"}
        self.ctx.takes_input.return_value = True
        _close_journal(self.ctx, "client")
        self.ctx.tap_key.assert_not_called()


def status(world=41, seat=7, **fields):
    sync = dict(ahead=3, ahead_bytes=200, world_bytes=7000, prefix=False, reused=False, retried=False)
    return dict(player_id=seat, player=dict(has_3d=True), line=dict(online=True),
                session=dict(state="ready", world_ready=True, world=world, transfer=seat != 1),
                game=dict(join=dict(state="joined"), save_sync=sync | fields))


class HostReload(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = Mock(failure=AssertionError)
        ctx.wait_for.side_effect = observe
        ctx.host.rpc.return_value = status(seat=1)
        ctx.guest.rpc.return_value = status()
        ctx.guest_receives_save.side_effect = lambda: JoinActions.guest_receives_save(ctx)

    def test_background_receipt_needs_both_counters_after_the_write(self):
        ctx = self.ctx
        ctx.player_command.side_effect = [status(), status(), status(ahead=4), status(ahead_bytes=250),
                                          status(ahead=4, ahead_bytes=250)]
        with ctx.guest_receives_save() as visit:
            self.assertEqual(visit, (41, 7))
            ctx.player_command.assert_called_once_with("client", {"cmd": "status"})
        self.assertEqual(ctx.player_command.call_count, 5)

    def test_unavailable_or_unrelated_status_cannot_prove_a_transfer(self):
        for bad in (status(world=42), status(seat=8), status(ahead=False), status(ahead_bytes=-1),
                    status(world_bytes=False), status(reused=1), status(prefix=None), status(retried=0),
                    dict(status(), game={}), dict(status(), player=None)):
            with self.subTest(bad=bad), self.assertRaises(AssertionError):
                self.ctx.player_command.return_value = bad
                _save_sync(self.ctx, (41, 7))

    def test_clock_alone_does_not_prove_that_the_guest_level_changed(self):
        ctx = self.ctx
        ctx.calendar.return_value = dict(hour=17)
        ctx.game_state.side_effect = [dict(time=dict(hour=17), level=9), dict(time=dict(hour=17), level=10)]
        JoinActions.moves_past_save(ctx, 9)
        self.assertEqual(ctx.game_state.call_count, 2)

    def reload(self, *, quick=False, menu=False, guest_key="0000000000000002", **changes):
        ctx = self.ctx
        host = dict(name="Same", level=3, key="0000000000000001",
                    magic=dict(left=f"0:{FLAMES:X}", shout=f"0:{UNRELENTING_FORCE:X}"))
        guest = dict(name="Same", level=9, key="0000000000000002", magic=dict(left="0:0", shout="0:0"))
        ctx.player_record.side_effect = [host, guest, host, host, dict(guest, key=guest_key)]
        ctx.player_rests.return_value = ctx.my_position.return_value = [1, 2, 3]
        ctx.calendar.return_value = dict(hour=12)
        ctx.make_host_quicksave.return_value = Path("Quicksave.ess")
        ctx.save_game.side_effect = [Path("chosen.ess"), Path("newer.ess")]
        ctx.saves_written.return_value = lambda: True
        ctx.host.rpc.side_effect = [status(seat=1), status(seat=1), status(42, 1), status(42, 1)]
        ctx.guest.rpc.side_effect = [status(), status(), status(), status(42)]
        verified = status(ahead=4, ahead_bytes=300)
        restored = status(42, **(dict(ahead=4, ahead_bytes=300, reused=True, world_bytes=0) | changes))
        ctx.player_command.side_effect = [status(), verified, restored]
        JoinActions.host_loads_party(ctx, quick, menu)

    def test_each_load_waits_for_a_new_shared_world_and_the_saved_character(self):
        for quick, menu in ((True, False), (False, True), (False, False)):
            with self.subTest(quick=quick, menu=menu):
                self.ctx.reset_mock()
                self.reload(quick=quick, menu=menu)
                ctx = self.ctx
                ctx.party_restored.assert_called_once_with(9)
                self.assertEqual(ctx.guest.rpc.call_count, 4)
                if quick:
                    ctx.press_key.assert_called_once_with("", QUICKLOAD_KEY)
                elif menu:
                    ctx.journal_new_save.assert_called_once_with("")
                    ctx.load_latest_from_menu.assert_called_once_with("", row=1)
                else:
                    ctx.run_console.assert_called_once_with("load chosen", timeout=195, _game=ctx.host)

    def test_rejects_a_retry_prefix_or_retransmission_even_after_joined(self):
        for change in (dict(retried=True), dict(prefix=True), dict(world_bytes=1), dict(reused=False)):
            with self.subTest(change=change), self.assertRaisesRegex(AssertionError, "did not reuse"):
                self.reload(**change)
        self.ctx.party_restored.assert_not_called()

    def test_same_name_does_not_hide_a_changed_character_key(self):
        with self.assertRaisesRegex(AssertionError, "restored key"):
            self.reload(guest_key="0000000000000003")
