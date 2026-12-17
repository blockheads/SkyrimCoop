"""Observe real Journal transitions and party reloads without launching Skyrim."""
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions import save_refusals, unflagged_saves
from .actions.join import JoinActions, _close_journal, _save_sync
from .checks import Missing, join as checks
from .common import (
    ESCAPE_KEY, FLAMES, JOURNAL_SYSTEM, LOAD_REFUSAL, QUICKLOAD_KEY, QUICKSAVE_KEY, SAVE_REFUSAL, TAB_KEY, UNRELENTING_FORCE,
)
from .errors import Inconclusive
from .scenarios.session import (
    guest_cannot_save, guest_quicksaves_after_loading_unflagged_save as guest_f5,
    host_quicksaves_after_loading_unflagged_save as host_f5,
)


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


def write_pair(path):
    path.write_bytes(b"TESV_SAVEGAME")
    path.with_suffix(".skse").write_bytes(b"SKSE")
    return path


class HostReload(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        ctx = self.ctx = Mock(failure=AssertionError, cleanup_errors=[])
        ctx.wait_for.side_effect = observe
        ctx.host.rpc.return_value = status(seat=1)
        ctx.guest.rpc.return_value = status()
        ctx.save_file.side_effect = lambda who, name: self.folder / f"{name}.ess"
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
                    dict(status(), game={}), dict(status(), game=dict(join=None)), dict(status(), player=None)):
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

        def command(who, line):
            if line.startswith("save "):
                write_pair(self.folder / f"{line[5:]}.ess")

        ctx.console_on.side_effect = command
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
                    chosen, newer = [c.args[1] for c in ctx.save_file.call_args_list]
                    self.assertNotEqual(chosen, newer)
                    ctx.run_console.assert_called_once_with(f"load {chosen}", timeout=195, _game=ctx.host)
                    self.assertEqual(list(self.folder.iterdir()), [])

    def test_an_occupied_save_slot_blocks_the_console_write(self):
        occupied = self.folder / "old.skse"
        occupied.write_bytes(b"keep")
        with patch.object(self.ctx, "save_file", return_value=self.folder / "OLD.ess") as slot:
            with self.assertRaisesRegex(Inconclusive, "unused save name"):
                self.reload()
            slot.assert_called_once()
        self.assertEqual(occupied.read_bytes(), b"keep")
        self.assertFalse(any(c.args[1].startswith("save ") for c in self.ctx.console_on.call_args_list))

    def test_rejects_a_retry_prefix_or_retransmission_even_after_joined(self):
        for change in (dict(retried=True), dict(prefix=True), dict(world_bytes=1), dict(reused=False)):
            with self.subTest(change=change), self.assertRaisesRegex(AssertionError, "did not reuse"):
                self.reload(**change)
        self.ctx.party_restored.assert_not_called()
        self.assertEqual(list(self.folder.iterdir()), [])

    def test_same_name_does_not_hide_a_changed_character_key(self):
        with self.assertRaisesRegex(AssertionError, "restored key"):
            self.reload(guest_key="0000000000000003")


class GuestCannotSave(unittest.TestCase):
    """The guest's and host's chats and the guest's save folder, as a working game leaves them."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        (self.folder / "Own.ess").write_bytes(b"own")
        ctx = self.ctx = Mock(failure=AssertionError, cleanup_errors=[])
        ctx.wait_for.side_effect = observe
        ctx.host_folder = self.folder / "host"
        ctx.host_folder.mkdir()
        ctx.make_host_quicksave.side_effect = lambda: write_pair(ctx.host_folder / "Quicksave0.ess")
        ctx.save_file.side_effect = lambda who, name: self.folder / f"{name}.ess"
        ctx.takes_input.return_value = True
        ctx.menus.return_value = {"HUD Menu"}
        ctx.journal_character_rows.return_value = dict(rows=[], saves=0)
        self.visit = dict(player_id=2, line=dict(online=True), session=dict(request="r", world=41, transfer=True))
        ctx.guest.read_status.side_effect = lambda live: self.visit
        self.chats = {"client": [], "": []}
        self.open = False
        self.doors = 0
        ctx.session_ui.side_effect = lambda who: dict(open=self.open, system=list(self.chats[who]))
        ctx.system_chat.side_effect = lambda who: list(self.chats[who])
        ctx.tap_key.side_effect = lambda who, key: setattr(self, "open", not self.open)
        ctx.console_on.side_effect = lambda who, line: self.told(LOAD_REFUSAL if line.startswith("load") else SAVE_REFUSAL)
        ctx.press_key.side_effect = lambda who, key: self.told(LOAD_REFUSAL if key == QUICKLOAD_KEY else SAVE_REFUSAL)
        ctx.journal_new_save.side_effect = self.journal
        ctx.travel.side_effect = self.door
        saves = patch.object(save_refusals.solo_save, "console_save")
        self.host_save = saves.start()
        self.addCleanup(saves.stop)

    def journal(self, who):
        if not who:
            return write_pair(self.ctx.host_folder / "Save1.ess")
        self.told(SAVE_REFUSAL)

    def told(self, line):
        self.chats["client"].append(line)

    def door(self, *args):
        self.doors += 1
        if self.doors == 1:
            self.told(SAVE_REFUSAL)

    def own_files(self):
        return sorted(p.name for p in self.folder.iterdir() if p.is_file())

    def test_each_attempt_is_explained_once_and_only_the_planted_files_go(self):
        guest_cannot_save.run(self.ctx)
        self.assertEqual(self.chats["client"], [SAVE_REFUSAL] * 3 + [LOAD_REFUSAL] * 2 + [SAVE_REFUSAL])
        self.assertEqual([c.args for c in self.ctx.press_key.call_args_list],
                         [("client", QUICKSAVE_KEY), ("client", QUICKLOAD_KEY)])
        self.assertEqual(self.ctx.travel.call_count, 2)
        self.assertEqual(self.ctx.journal_new_save.call_args_list, [call(""), call("client")])
        self.assertEqual(sorted(p.name for p in self.ctx.host_folder.iterdir()), ["Quicksave0.ess", "Quicksave0.skse"])
        self.host_save.assert_called_once()
        self.assertEqual(self.own_files(), ["Own.ess"])
        self.assertFalse(self.ctx.cleanup_errors)

    def rejected(self, error):
        with self.assertRaisesRegex(AssertionError, error):
            guest_cannot_save.run(self.ctx)
        self.host_save.assert_not_called()
        self.assertEqual(self.ctx.both_go.call_args, call(save_refusals.HOME_CELL))

    def test_a_second_autosave_notice_fails(self):
        self.ctx.travel.side_effect = lambda *args: self.told(SAVE_REFUSAL)
        self.rejected("second door autosave")

    def test_a_refusal_the_host_also_sees_is_not_private(self):
        def both(who, line):
            for chat in self.chats.values():
                chat.append(SAVE_REFUSAL)

        self.ctx.console_on.side_effect = both
        self.rejected("host's chat shows")

    def test_a_written_or_changed_save_fails_although_the_chat_refused_it(self):
        for name, error in (("Guest.ess", "wrote Guest.ess"), ("Own.ess", "changed Own.ess")):
            self.setUp()

            def save(who, name=name):
                if who:
                    (self.folder / name).write_bytes(b"longer than before")
                return self.journal(who)

            self.ctx.journal_new_save.side_effect = save
            with self.subTest(name=name):
                self.rejected(error)

    def test_a_load_that_changes_the_visit_fails(self):
        def load(who, line):
            if line.startswith("load"):
                self.visit = dict(self.visit, session=dict(self.visit["session"], world=42))
            self.told(LOAD_REFUSAL if line.startswith("load") else SAVE_REFUSAL)

        self.ctx.console_on.side_effect = load
        self.rejected("same visit.*world")

    def test_a_listed_save_fails_and_a_lost_guest_is_inconclusive(self):
        self.ctx.journal_character_rows.return_value = dict(rows=["0BADF00D"], saves=0)
        self.rejected("Journal Load still lists")
        self.ctx.guest.read_status.side_effect = lambda live: None
        with self.assertRaisesRegex(Inconclusive, "No live guest status"):
            guest_cannot_save.run(self.ctx)
        self.assertEqual(self.own_files(), ["Own.ess"])

    def test_host_must_actually_save_in_the_journal(self):
        self.ctx.journal_new_save.side_effect = None
        self.ctx.journal_new_save.return_value = None
        with self.assertRaisesRegex(AssertionError, "host Journal"):
            guest_cannot_save.run(self.ctx)
        self.ctx.make_host_quicksave.assert_not_called()

    def test_an_existing_guest_save_is_never_replaced(self):
        for name in ("Quicksave0.ess", "QUICKSAVE0.skse"):
            path = self.folder / name
            path.write_bytes(b"keep")
            with self.subTest(name=name), self.assertRaisesRegex(Inconclusive, "unused save name"):
                guest_cannot_save.run(self.ctx)
            self.assertEqual(path.read_bytes(), b"keep")
            path.unlink()
            self.assertEqual(self.own_files(), ["Own.ess"])

    def test_a_refusal_needs_a_readable_host_chat(self):
        with self.assertRaises(Missing):
            checks.private_notice({}, SAVE_REFUSAL)


SAFE = dict(character="0BADF00D", modded=True, game_modded=True)


class UnflaggedSaves(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.unrelated = self.folder / "Save22_0000002A_1_Other.ess"
        self.unrelated.write_bytes(b"keep")
        ctx = self.ctx = Mock(failure=AssertionError, cleanup_errors=[])
        ctx.wait_for.side_effect = observe
        ctx.saves_written.side_effect = lambda path: path.exists
        ctx.takes_input.return_value = True
        ctx.save_files.side_effect = lambda who: {p.name for p in self.folder.glob("*.ess")}
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        self.stack.enter_context(patch.object(
            unflagged_saves.native_save, "save_path", side_effect=lambda c, who, name: self.folder / f"{name}.ess"))

    def write_pair(self, stem):
        path = self.folder / f"{stem}.ess"
        path.write_bytes(b"TESV_SAVEGAME")
        path.with_suffix(".skse").write_bytes(b"SKSE")
        return path

    def left_alone(self):
        self.assertEqual(list(self.folder.iterdir()), [self.unrelated])
        self.assertEqual(self.unrelated.read_bytes(), b"keep")

    # The host

    def host(self, loaded=SAFE, listing=None, **timings):
        ctx = self.ctx
        own = dict(character="0000002A", modded=True, game_modded=True)
        reuse = dict(outcome="joined", world=42, from_store=True, retried=False, payload_bytes=0) | timings
        ctx.current_character.side_effect = [own, loaded, own]
        ctx.player_command.side_effect = [dict(game=dict(join=row)) for row in (
            dict(ahead=3), dict(ahead=4), dict(timings=reuse))]
        ctx.make_host_quicksave.side_effect = lambda: self.write_pair("Quicksave0_0BADF00D_1_QASmoke")
        ctx.scan_saves.return_value = dict(characters=["0BADF00D", "0C0FFEE0"])
        ctx.journal_character_rows.return_value = listing or dict(saves=1, rows=["0BADF00D", "0C0FFEE0", "FFFFFFFF"])
        with patch.object(unflagged_saves, "party_visit", side_effect=[(41, 7), (42, 7), (43, 7)]) as visit, \
                patch.object(unflagged_saves.native_save, "checkpoint"):
            try:
                host_f5.run(ctx)
            finally:
                self.assertEqual(visit.call_args_list, [call(ctx), call(ctx, (41, 7)), call(ctx, (42, 7))])
                loads = [c.args[1] for c in ctx.console_on.call_args_list]
                self.assertRegex(loads[0], "^load Save901_0BADF00D_0_")
                self.assertRegex(loads[1], "^load Save902_0000002A_1_")
                self.left_alone()

    def test_host_f5_belongs_to_the_loaded_character_and_every_playthrough_is_listed(self):
        self.host()
        self.ctx.make_host_quicksave.assert_called_once_with()
        self.assertFalse(self.ctx.cleanup_errors)

    def test_host_load_menu_needs_current_saves_both_playthroughs_and_show_all(self):
        rows = ["0BADF00D", "0C0FFEE0", "FFFFFFFF"]
        for listing in (dict(saves=0, rows=rows), dict(saves=1, rows=rows[:2]), dict(saves=1, rows=[rows[0], rows[2]])):
            self.ctx.reset_mock(side_effect=False)
            with self.subTest(listing=listing), self.assertRaisesRegex(AssertionError, "Host Load"):
                self.host(listing=listing)

    def test_an_unsafe_character_or_a_second_transfer_restores_before_any_f5(self):
        for loaded, timings, error in ((dict(SAFE, modded=False), {}, "Unsafe save character"),
                                       (dict(SAFE, character="0000002A"), {}, "Unsafe save character"),
                                       (SAFE, dict(from_store=False), "verified save"),
                                       (SAFE, dict(payload_bytes=10), "verified save"),
                                       (SAFE, dict(retried=True), "verified save")):
            self.ctx.reset_mock(side_effect=False)
            with self.subTest(error=error, timings=timings), self.assertRaisesRegex(AssertionError, error):
                self.host(loaded, **timings)
            self.ctx.make_host_quicksave.assert_not_called()

    # The guest

    def guest(self, back=None, restored=SAFE):
        ctx = self.ctx
        kept = dict(key="1234", items={"0:F": 12})
        solo = dict(items={"0:F": 17, "0:A": 3})
        ctx.player_record.side_effect = [kept, dict(items={}), solo, solo, kept, back or solo]
        ctx.current_character.side_effect = [SAFE, restored]  # 442580 adds the game's own flag to the name's
        ctx.guest.read_status.side_effect = [{}, dict(menus=["Main Menu"], player_id=0, session=dict(world_ready=False))]
        ctx.make_quicksave.side_effect = lambda who: self.write_pair("Quicksave0_0BADF00D_1_QASmoke")
        ctx.journal_character_rows.return_value = dict(saves=1, rows=["0BADF00D", "FFFFFFFF"])
        ctx.console_on.side_effect = lambda who, line: self.write_pair(line[5:]) if line.startswith("save ") else None
        with patch.object(unflagged_saves, "solo_from_menu") as start:
            try:
                guest_f5.run(ctx)
            finally:
                self.assertRegex(start.call_args.args[2], "^load Save904_0BADF00D_0_")
                ctx.disconnect_client.assert_called_once_with()
                ctx.quit_to_main_menu.assert_called_once_with("guest")
                self.assertEqual([c.kwargs["key"] for c in ctx.joins_picking.call_args_list], ["1234", "1234"])
                self.left_alone()

    def test_guest_f5_follows_its_own_restored_items_and_character(self):
        self.guest()
        self.ctx.make_quicksave.assert_called_once_with("guest")
        self.ctx.journal_character_rows.assert_called_once_with("guest")
        self.assertFalse(self.ctx.cleanup_errors)

    def test_guest_never_presses_f5_with_the_visits_items_or_an_unsafe_character(self):
        for back, restored, error in ((dict(items={"0:F": 12}), SAFE, "solo inventory"),
                                      (None, dict(SAFE, modded=False), "Unsafe save character"),
                                      (None, dict(SAFE, character="00000000"), "Unsafe save character"),
                                      (None, dict(SAFE, character="0000002A"), "Unsafe save character")):
            self.ctx.reset_mock(side_effect=False)
            with self.subTest(restored=restored), self.assertRaisesRegex(AssertionError, error):
                self.guest(back, restored)
            self.ctx.make_quicksave.assert_not_called()

    def test_a_failure_during_the_visit_leaves_it_before_quitting_to_the_menu(self):
        self.ctx.joins_picking.side_effect = [AssertionError("refused"), None]
        with self.assertRaisesRegex(AssertionError, "refused"):
            self.guest()
        told = [c[0] for c in self.ctx.method_calls if c[0] in ("disconnect_client", "quit_to_main_menu", "joins_picking")]
        self.assertEqual(told, ["joins_picking", "disconnect_client", "quit_to_main_menu", "joins_picking"])

    def test_guest_never_borrows_an_existing_playthrough(self):
        orphan = self.folder / "Quicksave0_0badf00d_1_QASmoke.skse"
        orphan.write_bytes(b"keep")
        with self.assertRaisesRegex(AssertionError, "already has files"):
            guest_f5.run(self.ctx)
        self.ctx.guest_leaves_to_main_menu.assert_not_called()
        self.ctx.console_on.assert_not_called()
        self.assertEqual(orphan.read_bytes(), b"keep")

    def test_a_quicksave_of_another_character_or_flag_is_rejected(self):
        row = dict(stem="Quicksave0_0BADF00D_1_QASmoke", character=SAFE)
        self.assertEqual(checks.quicksave_problems(row), [])
        for stem in ("Quicksave0_0000002A_1_QASmoke", "Quicksave0_0BADF00D_0_QASmoke", "Autosave1_0BADF00D_1_QASmoke"):
            self.assertTrue(checks.quicksave_problems(dict(row, stem=stem)))
        with self.assertRaises(Missing):
            checks.loaded_character({}, "0BADF00D", modded=True)
