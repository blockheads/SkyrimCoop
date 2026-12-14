"""Evidence for a real visit and the return to the solo inn, without starting Skyrim."""
import hashlib
import tempfile
import unittest
from pathlib import Path, PureWindowsPath
from unittest.mock import Mock, call, patch

from .common import ENTER_KEY, INN, PREFIX_STEM
from .errors import Inconclusive
from .scenarios import visit_exit


class VisitExit(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=AssertionError)
        self.ready = dict(request="first join 2468", state="ready", port=2468, world=17, world_ready=True, transfer=True)
        actor = dict(has_3d=True, position=[18, 20, 24])
        self.live = dict(player_id=2, player=actor, session=self.ready, line=dict(online=True, sent=398, received=412),
                         menus=["HUD Menu"])
        self.solo = dict(player_id=0, player=actor, session=dict(self.ready, state="disconnected", transfer=False, world=0),
                         line=dict(online=False), menus=["HUD Menu"])
        self.fresh = dict(self.solo, boot=dict(command=f"coc {INN}"), session=dict(state="idle", world_ready=True))

    def test_reject_a_loaded_save_an_existing_session_or_the_wrong_cell_before_setup(self):
        for bad in (dict(boot=dict(command="load Save1")), dict(boot=dict(command="coc Riverwood")),
                    dict(session=dict(state="ready", world_ready=True)), dict(session=dict(state="idle", world_ready=False))):
            with self.subTest(bad=bad), self.assertRaisesRegex(Inconclusive, "guest.*start fresh games"):
                self.ctx.player_command.side_effect = [self.fresh, self.fresh | bad]
                visit_exit.run(self.ctx)
        self.ctx.start_session.assert_not_called()
        self.ctx.console_on.assert_not_called()

    def test_only_the_two_test_prefixes_and_their_own_native_folders_are_allowed(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(visit_exit, "TEST_HOME", Path(temp)), \
                patch.object(visit_exit, "WINDOWS", False):
            prefix = Path(temp) / f"{PREFIX_STEM}-client"
            docs = prefix / "pfx/drive_c/users/steamuser/Documents/My Games/Skyrim Special Edition"
            docs.mkdir(parents=True)
            self.ctx.guest.prefix = prefix
            self.ctx.guest.my_games = docs
            self.ctx.game.return_value = self.ctx.guest
            expected = PureWindowsPath("C:/", *docs.relative_to(prefix / "pfx/drive_c").parts, "Saves")
            self.ctx.player_command.return_value = dict(path=str(expected))
            self.assertEqual(visit_exit.profiles(self.ctx, "guest"), docs / "SkyrimCoop/characters")
            with self.assertRaises(AssertionError):
                visit_exit.profiles(self.ctx, "host")
            self.ctx.player_command.return_value = dict(path=r"D:\Shared\Saves")
            with self.assertRaises(AssertionError):
                visit_exit.profiles(self.ctx, "guest")
            self.ctx.player_command.return_value = dict(path=str(expected))
            for directory in ("Saves", "SkyrimCoop"):
                link = docs / directory
                link.symlink_to(temp, target_is_directory=True)
                with self.assertRaises(AssertionError):
                    visit_exit.profiles(self.ctx, "guest")
                link.unlink()
            with patch.object(visit_exit, "WINDOWS", True), self.assertRaises(AssertionError):
                visit_exit.profiles(self.ctx, "guest")

    def test_one_process_cannot_supply_both_games(self):
        self.ctx.player_command.return_value = self.fresh
        self.ctx.game_process.return_value = 177
        with patch.object(visit_exit, "profiles"), self.assertRaisesRegex(AssertionError, "two separate"):
            visit_exit.run(self.ctx)
        self.ctx.start_session.assert_not_called()
        self.ctx.console_on.assert_not_called()

    def test_a_new_connection_needs_its_own_world_transfer_and_two_way_enet_traffic(self):
        self.assertTrue(visit_exit.playing(self.live, self.ready, guest=True))
        self.assertTrue(visit_exit.playing(dict(self.live, player_id=3), self.ready, guest=True))
        for change in (dict(world=18), dict(port=1), dict(request="older join 2468"), dict(transfer=False),
                       dict(state="joining"), dict(world_ready=False)):
            self.assertFalse(visit_exit.playing(dict(self.live, session=self.ready | change), self.ready, guest=True))
        for change in (dict(player_id=1), dict(player=2), dict(player=None), dict(line=dict(self.live["line"], sent=0)),
                       dict(line=dict(self.live["line"], received=0)), dict(line=dict(self.live["line"], online=False))):
            self.assertFalse(visit_exit.playing(self.live | change, self.ready, guest=True))

    def test_return_requests_the_host_copy_by_full_id_and_checks_the_original_visit(self):
        solo = dict(level=12, gold=74, name="Alex")
        prior = dict(level=9, gold=60, name="Alex")
        self.assertEqual(visit_exit.selection(2468, solo, None), ("join 2468", solo))
        identity = (1 << 63) + 71
        self.assertEqual(visit_exit.selection(2468, solo, (identity, prior)),
                         (f"join 2468 pick host {identity}", prior))

    def test_disconnected_alone_cannot_prove_a_return_or_a_host_menu(self):
        self.assertTrue(visit_exit.departed(self.solo, self.ready, menu=False))
        self.assertFalse(visit_exit.departed(self.solo, self.ready, menu=True))
        menu = dict(self.solo, menus=["Main Menu"], session=dict(self.solo["session"], world_ready=False))
        self.assertFalse(visit_exit.departed(menu, self.ready, menu=True))
        del menu["player"]
        self.assertTrue(visit_exit.departed(menu, self.ready, menu=True))
        self.assertFalse(visit_exit.departed(dict(menu, player_id=1), self.ready, menu=True))
        self.assertFalse(visit_exit.departed(dict(menu, menus=["Main Menu", "Loading Menu"]), self.ready, menu=True))
        self.assertFalse(visit_exit.departed(menu, self.ready, menu=False))
        for change in (dict(world=17), dict(request="old"), dict(transfer=True), dict(world_ready=False),
                       dict(state="ready")):
            self.assertFalse(visit_exit.departed(dict(self.solo, session=self.solo["session"] | change),
                                                self.ready, menu=False))
        for change in (dict(player_id=2), dict(player_id=False), dict(player=None), dict(player=0),
                       dict(menus=["Loading Menu"]), dict(line=dict(online=True))):
            self.assertFalse(visit_exit.departed(self.solo | change, self.ready, menu=False))

    def test_a_missing_view_before_the_private_load_cannot_finish_the_return(self):
        early = dict(self.solo, ok=True)
        final = dict(early, frames=91)
        rpc = self.ctx.game.return_value.rpc
        rpc.side_effect = [early, dict(lines=[dict(seq=79, text="Local session closed: ")]),
                           None, dict(early, menus=["Loading Menu"]), final,
                           dict(lines=[dict(seq=81, text="Local session closed: ")])]

        def wait(label, observe, timeout, **kwargs):
            for _ in range(3):
                self.assertIsNone(observe())
            return observe()

        self.ctx.wait_for.side_effect = wait
        with patch.object(visit_exit, "log"):
            seen = visit_exit.wait_status(self.ctx, "guest", "returned", lambda s: visit_exit.departed(
                s, self.ready, menu=False), closed_since=80)
        self.assertEqual(seen, final)
        rpc.assert_called_with({"cmd": "log_trail", "since": 80})

    def test_preserve_the_host_and_distinguish_a_previous_visit_from_the_new_one(self):
        host = dict(id=71, level=1, gold=0)
        previous = dict(id=72, level=9, gold=60)
        guest = dict(id=73, level=12, gold=101)
        records = dict(player=71, characters=[previous, host, guest])
        self.assertEqual(visit_exit.guest_id(records, guest), 73)
        self.assertIsNone(visit_exit.guest_id(records, host))
        for other in (dict(guest, id=74), dict(previous, id=73), dict(guest, id=0)):
            self.assertIsNone(visit_exit.guest_id(dict(records, characters=[host, guest, other]), guest))
        self.assertIsNone(visit_exit.guest_id(dict(records, player=74), guest))

    def test_stored_gold_needs_the_right_character_body_and_digest(self):
        # Wire v12, character 300, player subject 2, life 1, one plain gold stack of 37.
        payload = bytes.fromhex("0c ac02 8280808010 01 01 0f0000004a00")
        record = payload + hashlib.sha256(payload).digest()
        self.assertEqual(visit_exit.portable_gold(record, 300, 2), 37)
        for data, identity, seat in ((record, 301, 2), (record, 300, 3), (record[:-1], 300, 2),
                                     (payload[:8] + hashlib.sha256(payload[:8]).digest(), 300, 2)):
            with self.assertRaises(ValueError):
                visit_exit.portable_gold(data, identity, seat)

    def test_the_host_world_or_the_other_backup_cannot_pass_as_the_solo_character(self):
        solo = dict(installed=False, name="Prisoner", gold=37, level=9, race=1, base="inn", base_bytes=50,
                    skills="local", perks=[], spells=[], globals=3, worn=2, favorites=0)
        for change in (dict(installed=True), dict(gold=60), dict(level=12), dict(base="host"), dict(skills="prior")):
            self.ctx.player_command.return_value = solo | change
            with self.subTest(change=change), self.assertRaises(AssertionError):
                visit_exit.same_character(self.ctx, "guest", solo, installed=False)
        for records in (dict(player=717, characters=[]), dict(player=0, characters=[dict(id=717)])):
            self.ctx.player_command.return_value = records
            with self.assertRaises(AssertionError):
                visit_exit.solo_records(self.ctx, "guest")

    def test_guest_submits_leave_once_and_host_uses_the_native_menu(self):
        visit_exit.leave(self.ctx, host_menu=False)
        self.ctx.tap_key.assert_called_once_with("guest", ENTER_KEY)
        self.assertEqual(self.ctx.key.call_args_list, [call("guest", ENTER_KEY, True), call("guest", ENTER_KEY, False)])
        self.ctx.type_text.assert_called_once_with("guest", "/leave")
        self.ctx.player_command.assert_not_called()
        visit_exit.leave(self.ctx, host_menu=True)
        self.ctx.player_command.assert_called_once_with("host", {"cmd": "main_menu"})
