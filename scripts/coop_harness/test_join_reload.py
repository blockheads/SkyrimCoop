"""Observe real Journal transitions and party reloads without launching Skyrim."""
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.join import JoinActions, _close_journal, _save_sync
from .common import ESCAPE_KEY, FLAMES, JOURNAL_SYSTEM, QUICKLOAD_KEY, TAB_KEY, UNRELENTING_FORCE
from .scenarios import join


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


class WorldCache(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = Mock(failure=AssertionError)
        ctx.wait_for.side_effect = observe
        ctx.host.rpc.return_value = status(seat=1)
        ctx.guest.rpc.return_value = status()
        self.key = "0000000000000017"
        ctx.player_record.return_value = dict(key=self.key)
        self.frames = "Last 10.0s, frame p50 16.0 ms, p95 18.0 ms, co-op update p95 0.40 ms."
        self.network = "Network messages: 8.0 KiB/s over 10 s, before compression."
        self.row = dict(player="Rin", rtt_ms=3, loss_percent=0.1)

    def test_leave_and_rejoin_in_one_process_can_get_a_new_seat(self):
        ctx = self.ctx
        warm = status(seat=8, prefix=True, world_bytes=3499)
        ctx.guest.rpc.side_effect = [status(), warm]
        ctx.player_command.side_effect = [status(), warm, dict(line=dict(connections=[self.row])),
                                          dict(line=dict(connections=[self.row]))]
        ctx.session_ui.side_effect = [dict(system=[]), dict(system=[self.frames, self.network])] * 2
        with tempfile.TemporaryDirectory() as folder, patch.object(join, "TRACES", Path(folder)):
            join.scenario_guest_reuses_world_cache(ctx)
            cold, again = json.loads(next(Path(folder).glob("*-world-cache.json")).read_text())
        self.assertEqual([cold["player_id"], again["player_id"]], [7, 8])
        self.assertEqual([cold["world_bytes"], again["world_bytes"]], [7000, 3499])
        ctx.restart_client_at_main_menu.assert_called_once_with()
        ctx.guest_leaves_to_main_menu.assert_called_once_with()
        self.assertEqual([pick.kwargs["key"] for pick in ctx.joins_picking.call_args_list], [self.key, self.key])
        self.assertEqual(ctx.steam_command.call_args_list, [call("", "/perf"), call("client", "/perf")])
        ctx.game.assert_not_called()

    def test_a_cache_hit_is_not_a_delta_and_half_is_not_under_half(self):
        ctx = self.ctx
        ctx.player_command.return_value = status()
        cold = join._world_transfer(ctx, self.key)
        for change in (dict(world_bytes=3500), dict(prefix=False), dict(retried=True),
                       dict(world_bytes=0), dict(reused=True), dict(world=42)):
            with self.subTest(change=change), self.assertRaises(AssertionError):
                ctx.host.rpc.return_value = status(world=change.get("world", 41), seat=1)
                sample = status(**(dict(prefix=True, world_bytes=500) | change))
                ctx.guest.rpc.return_value = ctx.player_command.return_value = sample
                join._world_transfer(ctx, self.key, cold)

    def test_a_cold_transfer_cannot_already_use_a_prefix(self):
        self.ctx.player_command.return_value = status(prefix=True)
        with self.assertRaisesRegex(AssertionError, "first join"):
            join._world_transfer(self.ctx, self.key)

    def test_frame_report_alone_or_old_network_text_cannot_pass(self):
        ctx = self.ctx
        full = [self.frames, self.network]
        for rows, previous, after in (([self.row], [], [self.frames]), ([self.row], [self.network], full),
                                      (None, [], full), ([dict(self.row, rtt_ms=None)], [], full)):
            ctx.session_ui.side_effect = [dict(system=previous), dict(system=after)]
            ctx.player_command.return_value = dict(line=dict(connections=rows))
            with self.subTest(rows=rows, after=after), self.assertRaisesRegex(AssertionError, "RTT/loss"):
                join._transfer_report(ctx, "")
