"""Native save observations and file ownership, without running Skyrim."""
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import Mock

from .actions.join import JoinActions
from .reporting import Reporting
from .scenarios import native_save, solo_save
from .runtime import Runtime


class NativeSave(unittest.TestCase):
    def test_a_known_reload_must_use_verified_data_and_send_zero_world_bytes(self):
        counters = dict(ahead=1, ahead_bytes=48731, world_bytes=0, reused=True, retried=False)
        self.ctx.player_command.return_value = {"game": {"save_sync": counters}}
        native_save.require_reuse(self.ctx)
        for change in (dict(world_bytes=1), dict(world_bytes=False), dict(retried=True), dict(reused=1),
                       dict(ahead_bytes=None), dict(ahead=-1)):
            self.ctx.player_command.return_value = {"game": {"save_sync": dict(counters, **change)}}
            with self.assertRaises(AssertionError):
                native_save.require_reuse(self.ctx)

    def test_a_temporary_copy_cannot_come_back_as_a_local_actor(self):
        previous = dict(mode="copy", form=0xFF000830, handle=193, base_form=0xFF00082F)
        local = dict(previous, mode="local")
        self.assertEqual(native_save.same_spawn(previous, [local]), local)
        for change in (dict(handle=211), dict(form=0xFF000940), dict(base_form=0xFF000931), dict(mode="copy")):
            self.assertIsNone(native_save.same_spawn(previous, [dict(local, **change)]))

    def setUp(self):
        self.ctx = Reporting()
        self.ctx.wait_for = self.observe
        self.ctx.failure = AssertionError
        self.ctx.player_command = Mock()
        self.ctx.console_on = Mock()
        self.ctx.saves_written = Mock()

    @staticmethod
    def observe(label, predicate, timeout, **kwargs):
        result = predicate()
        if not result:
            raise AssertionError(label)
        return result

    def test_old_world_split_party_and_unfinished_guest_do_not_count_as_a_reload(self):
        session = dict(world=82, world_ready=True, state="ready", transfer=True)
        host = dict(player_id=1, player=dict(has_3d=True), session=dict(session, transfer=False), line=dict(online=True))
        guest = dict(host, player_id=2, session=session)
        seen = dict(host=host, guest=guest)
        self.assertEqual(native_save.shared_world(seen, 81), 82)
        self.assertIsNone(native_save.shared_world(seen, 82))
        for bad in (dict(guest, player_id=3), dict(guest, player=2), dict(guest, player=None),
                    dict(guest, line=dict(online=False))):
            self.assertIsNone(native_save.shared_world(dict(host=host, guest=bad), 81))
        self.assertIsNone(native_save.shared_world(dict(host=dict(host, player_id=True), guest=guest), 81))
        for change in (dict(world=81), dict(transfer=False), dict(world_ready=False), dict(state="disconnected")):
            seen["guest"] = dict(guest, session=session | change)
            self.assertIsNone(native_save.shared_world(seen, 81))

    def test_host_records_must_identify_both_characters_and_match_exact_counts(self):
        host = dict(id=8, gold=140, level=1)
        guest = dict(id=9, gold=200, level=9)
        expected = dict(host=host, guest=guest)
        reply = dict(player=8, characters=[guest, host])
        self.ctx.player_command.return_value = reply
        self.assertEqual(native_save.expect_counts(self.ctx, expected, archive=True), expected)
        for rows in ([host], [host, host], [host, guest, guest], [host, dict(guest, gold=177)],
                     [host, dict(guest, level=1)], [host, dict(guest, id=10)]):
            self.ctx.player_command.return_value = dict(reply, characters=rows)
            with self.assertRaisesRegex(AssertionError, "host party records"):
                native_save.expect_counts(self.ctx, expected, archive=True)

    def test_load_needs_its_own_refusal_after_the_command(self):
        self.ctx.player_command.side_effect = [
            {"next": 73, "lines": []},
            {"next": 74, "lines": [{"text": "Save or load declined: Only the host saves"}]},
        ]
        with self.assertRaisesRegex(AssertionError, "Only the host loads"):
            native_save.refused(self.ctx, "load sample", "Only the host loads")
        self.ctx.player_command.assert_called_with("guest", {"cmd": "log_trail", "since": 73})
        self.ctx.console_on.assert_called_once_with("guest", "load sample")

    def test_redirected_native_save_folder_is_refused(self):
        with tempfile.TemporaryDirectory() as root:
            prefix = Path(root)
            path = prefix / "pfx/drive_c/users/steamuser/Saves/sample.ess"
            path.parent.mkdir(parents=True)
            self.ctx.game = Mock(return_value=Mock(prefix=prefix))
            self.ctx.save_file = Mock(return_value=path)
            self.ctx.player_command.return_value = {"path": "C:/Users/steamuser/Saves"}
            self.assertEqual(native_save.save_path(self.ctx, "host", "sample"), path)
            self.ctx.player_command.return_value = {"path": "D:/Saves"}
            with self.assertRaisesRegex(AssertionError, "expected Skyrim"):
                native_save.save_path(self.ctx, "host", "sample")

    def test_either_existing_half_in_either_folder_blocks_the_save(self):
        with tempfile.TemporaryDirectory() as root, ExitStack() as files:
            host, guest = self.paths(root)
            for path in (host, guest):
                for suffix in (".ess", ".SKSE"):
                    existing = path.with_suffix(suffix)
                    existing.write_bytes(b"keep")
                    with self.assertRaisesRegex(AssertionError, "unused save name"):
                        native_save.checkpoint(self.ctx, files, host, guest)
                    self.assertEqual(existing.read_bytes(), b"keep")
                    existing.unlink()
            self.ctx.console_on.assert_not_called()

    def test_copy_is_exclusive_and_cleanup_preserves_replacements(self):
        with tempfile.TemporaryDirectory() as root:
            host, guest = self.paths(root)

            def save(who, command):
                self.assertEqual((who, command), ("host", "save sample"))
                host.write_bytes(b"TESV_SAVEGAME")
                host.with_suffix(".skse").write_bytes(b"SKSE")

            self.ctx.console_on.side_effect = save
            self.ctx.saves_written.return_value = host.exists
            with ExitStack() as files:
                native_save.checkpoint(self.ctx, files, host, guest)
                self.assertEqual(guest.read_bytes(), host.read_bytes())
                self.assertEqual(guest.with_suffix(".skse").read_bytes(), b"SKSE")
                other = guest.with_name("another.ess")
                other.write_bytes(b"replacement")
                other.replace(guest)
            self.assertEqual(guest.read_bytes(), b"replacement")
            self.assertFalse(host.exists())
            self.assertFalse(host.with_suffix(".skse").exists())
            self.assertFalse(guest.with_suffix(".skse").exists())

            guest.unlink()

            def collision(*args):
                save(*args)
                guest.write_bytes(b"keep")

            self.ctx.console_on.side_effect = collision
            with ExitStack() as files, self.assertRaises(FileExistsError):
                native_save.checkpoint(self.ctx, files, host, guest)
            self.assertEqual(guest.read_bytes(), b"keep")

    def test_overwrite_checks_the_selected_pair_before_confirming_with_enter(self):
        actions = Mock()
        actions.wait_for = self.observe
        state = {"iCurrentState": 2, "SaveLoadListHolder.List_mc.entryList.length": 2}
        JoinActions.confirm_overwrite(actions, "", state.get, actions.check_pair)
        actions.check_pair.assert_called_once_with(2)
        actions.hold_key.assert_called_once_with("", "Return", 0.16)
        actions.hold_key.reset_mock()
        actions.check_pair.side_effect = AssertionError("Unowned save")
        with self.assertRaises(AssertionError):
            JoinActions.confirm_overwrite(actions, "", state.get, actions.check_pair)
        actions.hold_key.assert_not_called()

    def test_a_missing_heartbeat_while_joining_fails_only_after_the_game_process_exits(self):
        with tempfile.TemporaryDirectory() as root:
            game = Mock(control=Path(root), name="client")
            game.read_status.return_value = None
            self.ctx.game = Mock(return_value=game)
            self.ctx.prefix_processes = Mock(side_effect=[[4], []])

            def poll(label, ready, timeout, **kwargs):
                self.assertIsNone(ready())
                ready()

            self.ctx.wait_for = poll
            with self.assertRaisesRegex(AssertionError, "client.*exited"):
                Runtime.start_session(self.ctx, "join 19", _game=game)

    def test_solo_waits_for_the_load_fade_even_after_the_hud_returns(self):
        self.ctx.menus = Mock(return_value={"HUD Menu", "Fader Menu"})
        self.ctx.takes_input = Mock(return_value=False)
        self.assertFalse(solo_save.ready(self.ctx))
        self.ctx.menus.return_value = {"HUD Menu", "LoadWaitSpinner"}
        self.ctx.takes_input.return_value = True
        self.assertTrue(solo_save.ready(self.ctx))

    def test_journal_overwrite_requires_exactly_the_unchanged_pair_created_here(self):
        with tempfile.TemporaryDirectory() as root:
            save = Path(root) / "save.ess"
            pair = (save, save.with_suffix(".skse"))
            for path in pair:
                path.write_bytes(b"test")
            before = {path: path.stat() for path in pair}
            solo_save.verify_only_save(self.ctx, save, before, 2)
            for rows in (None, 1, 3):
                with self.assertRaises(AssertionError):
                    solo_save.verify_only_save(self.ctx, save, before, rows)
            other = Path(root) / "other.ess"
            other.touch()
            with self.assertRaises(AssertionError):
                solo_save.verify_only_save(self.ctx, save, before, 2)
            other.replace(save)
            with self.assertRaises(AssertionError):
                solo_save.verify_only_save(self.ctx, save, before, 2)

    def test_solo_rejects_any_refused_write_even_if_a_file_appeared(self):
        counts = {"busy": {"total": 0}, "missing_record": {"total": 0}}
        self.ctx.player_command.return_value = {"session": {"save_refusals": counts}, "line": {"online": False}}
        solo_save.refusals(self.ctx)
        counts["missing_record"]["total"] = 1
        with self.assertRaises(AssertionError):
            solo_save.refusals(self.ctx)

    @staticmethod
    def paths(root):
        paths = [Path(root, who, "sample.ess") for who in ("host", "guest")]
        for path in paths:
            path.parent.mkdir()
        return paths
