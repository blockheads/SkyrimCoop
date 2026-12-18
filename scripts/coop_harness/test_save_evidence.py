"""Replay native save, solo menu and party reload evidence without Skyrim."""
import json
import unittest
from contextlib import ExitStack
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import Mock, call, patch

from .actions import party_save
from .actions.input import InputActions
from .checks import Missing, join, saves
from .common import ACTIVATE_KEY, DOWN_KEY, QUICKLOAD_KEY, QUICKSAVE_KEY
from .errors import Inconclusive, TestFailure
from .actions import native_save, solo_save


def wait(label, predicate, seconds, *, explain):
    if not predicate():
        raise TestFailure(f"{label} after {seconds}s: {explain()}")


def status(seat, world, **session):
    return dict(ok=True, player_id=seat, player=dict(has_3d=True), line=dict(online=True),
                session=dict(dict(world_ready=True, state="ready", world=world, transfer=seat == 2), **session))


class SaveEvidence(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=TestFailure, cleanup_errors=[])
        self.ctx.game.side_effect = {"host": self.ctx.host, "guest": self.ctx.guest}.__getitem__

    def last(self):
        return json.loads(json.dumps(self.ctx.observe.call_args.kwargs))

    def test_reload_keeps_both_worlds_and_never_repolls_a_disconnect(self):
        ctx = self.ctx
        ctx.host.rpc.return_value = status(1, 82)
        ctx.guest.rpc.return_value = status(2, 81, transfer=False)
        with self.assertRaisesRegex(TestFailure, "81.*82.*transfer"):
            native_save.wait_world(ctx, 81)
        self.assertEqual(ctx.host.rpc.call_count, 1)
        self.assertEqual(ctx.guest.rpc.call_count, 1)
        self.assertEqual(join.world_problems(self.last()["row"]), self.last()["differences"])
        ctx.guest.rpc.return_value = status(2, 82)
        self.assertEqual(native_save.wait_world(ctx, 81), 82)
        ctx.host.rpc.return_value = None
        with self.assertRaises(Inconclusive):
            native_save.wait_world(ctx, 81)
        ctx.guest.rpc.return_value = status(2, 82, state="disconnected")
        with self.assertRaisesRegex(TestFailure, "guest.*disconnected") as error:
            native_save.wait_world(ctx, 81)
        self.assertEqual(error.exception.verdict, "FAIL")
        self.assertEqual(ctx.guest.rpc.call_count, 4)

    def test_a_later_admission_may_take_a_later_seat_only_when_no_seat_is_asked_for(self):
        ctx = self.ctx
        ctx.host.rpc.return_value = status(1, 82)
        ctx.guest.rpc.return_value = status(5, 82, transfer=True)
        self.assertEqual(native_save.wait_world(ctx, seat=None), 82)
        with self.assertRaisesRegex(TestFailure, "changed seat 2 to 5"):
            native_save.wait_world(ctx)

    def test_nullable_stage_survives_archive_replay_but_a_missing_key_cannot_match_it(self):
        host = dict(id=41, gold=2, level=1, alive=True, vampire_stage=None)
        guest = dict(id=0xF0123456789ABCDE, gold=9, level=10, alive=False, vampire_stage=3)
        expected = dict(host=host, guest=guest)
        self.ctx.player_command.return_value = dict(ok=True, player=41, characters=[guest, host])
        self.assertEqual(native_save.expect_counts(self.ctx, expected, archive=True), expected)
        row = self.last()["row"]
        self.assertEqual(saves.count_problems(row), [])
        guest, host = row["archive"]["characters"]
        del host["vampire_stage"]
        with self.assertRaises(Missing):
            saves.count_problems(row)
        host.update(gold=5, vampire_stage=1)
        guest.update(alive=True, level=1, vampire_stage=None)
        self.assertEqual(len(saves.count_problems(row)), 5)
        row["archive"]["characters"] = []
        self.assertTrue(saves.count_problems(row))

    def test_late_archive_cannot_agree_with_stale_native_gold(self):
        host, guest = dict(id=41, gold=10, level=1), dict(id=42, gold=22, level=9)
        archive = dict(player=41, characters=[guest, host])
        self.ctx.player_command.side_effect = [
            host, guest, dict(player=0, characters=[]), host, dict(guest, gold=23), archive]

        def poll(label, predicate, seconds, *, explain):
            self.assertEqual(seconds, 15)
            if not predicate() and not predicate():
                raise TestFailure(explain())

        self.ctx.wait_for = poll
        with self.assertRaisesRegex(TestFailure, "guest.*gold was 23"):
            party_save.confirm(self.ctx, dict(host=host, guest=guest))
        self.assertEqual(self.ctx.player_command.call_count, 6)
        self.assertEqual(saves.confirmed(self.last()["row"]), self.last()["differences"])

    def test_missing_character_gold_is_a_gap_and_a_boolean_is_never_one_gold(self):
        for value in (None, {"gold": True}, {"ok": False, "error": "missing player race"}):
            self.ctx.player_command.return_value = value
            with self.subTest(value=value), self.assertRaises(Inconclusive):
                native_save.expect_counts(self.ctx, {"host": {"gold": 1}})
        self.ctx.player_command.return_value = {"gold": 0}
        with self.assertRaisesRegex(TestFailure, "gold was 0") as error:
            native_save.expect_counts(self.ctx, {"host": {"gold": 1}})
        self.assertEqual(error.exception.verdict, "FAIL")

    def test_save_needs_both_counters_to_advance_and_explains_the_last_poll(self):
        before = dict(ahead=3, ahead_bytes=100, world_bytes=20)
        after = dict(before, ahead=4, ahead_bytes=200)
        self.assertEqual(join.ahead_problems(dict(before=before, after=after)), [])
        for key in ("ahead", "ahead_bytes"):
            stalled = dict(after, **{key: before[key]})
            self.assertIn(key, join.ahead_problems(dict(before=before, after=stalled))[0])
        self.ctx.player_command.side_effect = [dict(game=dict(save_sync=data)) for data in (before, before)]
        actor = dict(form=0xFF000812, base_form=0xFF000811, subject=(1 << 32) | 2, handle=17, game_flags=128)
        with (patch.object(native_save, "saved_copies", return_value=dict(host=[actor], guest=[actor])),
              patch.object(native_save, "checkpoint") as write,
              self.assertRaisesRegex(TestFailure, "ahead.*ahead_bytes")):
            native_save.save_party(self.ctx, None, None, None, None, spawn=True)
        write.assert_called_once()
        self.assertEqual(self.ctx.player_command.call_count, 2)
        self.assertEqual(self.last()["row"], dict(before=before, after=before))

    def test_both_native_difficulties_are_read_even_if_the_host_party_value_is_wrong(self):
        self.ctx.player_command.side_effect = [dict(game=dict(party_difficulty=n)) for n in (1, 2)]
        self.ctx.difficulty.side_effect = [3, 4]
        with self.assertRaisesRegex(TestFailure, "host.*guest"):
            native_save.require_difficulty(self.ctx, 0)
        self.assertEqual(self.ctx.difficulty.call_args_list, [call("host"), call("guest")])
        self.assertEqual(len(self.last()["differences"]), 4)

    def test_a_readable_party_without_a_setting_is_different_from_no_status(self):
        self.ctx.difficulty.return_value = 0
        self.ctx.player_command.return_value = dict(game={})
        with self.assertRaisesRegex(TestFailure, "difficulty unset") as error:
            native_save.require_difficulty(self.ctx, 0)
        self.assertEqual(error.exception.verdict, "FAIL")
        self.ctx.player_command.return_value = None
        with self.assertRaises(Inconclusive):
            native_save.require_difficulty(self.ctx, 0)

    def test_serialized_copy_does_not_hide_a_missing_delete_target(self):
        row = dict(changes={}, deletes=[dict(form=12, missing=False, queue=1)])
        self.assertEqual(saves.save_contents(row), [])
        row["changes"]["FF000812"] = dict(type="ACHR", flags=4, version=1)
        row["deletes"].append(dict(form=0xFF000910, missing=True, queue=3))
        problems = saves.save_contents(row)
        self.assertIn("FF000812", problems[0])
        self.assertIn("FF000910", problems[1])
        unreadable = dict(changes={}, error="unsupported Papyrus queue")
        with self.assertRaises(Missing):
            saves.save_contents(unreadable)
        self.assertIn("FF000812", saves.save_contents(dict(unreadable, changes=row["changes"]))[0])

    def test_party_reports_both_unexpected_refusals_and_an_unreadable_count(self):
        counts = {who: {k: dict(total=0, autosaves=0) for k in saves.REASONS} for who in saves.PLAYERS}
        counts["guest"]["guest_save"].update(total=2, quick=0)
        counts["guest"]["other"] = dict(total=0, autosaves=0)
        self.assertEqual(saves.party_refusals(counts, 2), [])
        for reason, key in (("other", "total"), ("guest_save", "quick")):
            counts["guest"][reason][key] = 1
            self.assertIn(key, saves.party_refusals(counts, 2)[0])
            counts["guest"][reason][key] = 0
        counts["guest"]["guest_load"]["total"] = 1
        self.assertIn("guest_load", saves.party_refusals(counts, 2)[0])
        self.assertEqual(saves.party_refusals(counts, 2, 1), [])
        counts["guest"]["guest_load"]["total"] = 0
        counts["guest"]["guest_save"]["autosaves"] = 1
        counts["host"]["busy"]["total"] = 1
        problems = saves.party_refusals(counts, 2)
        self.assertIn("host", problems[0])
        self.assertIn("guest", problems[1])
        counts["guest"]["guest_save"]["autosaves"] = 0
        counts["host"]["busy"]["total"] = False
        with self.assertRaises(Missing):
            saves.party_refusals(counts, 2)

    def test_exterior_requires_explicit_finished_loading_and_matching_destinations(self):
        outside = dict(ok=True, cell_attached=True, has_3d=True, worldspace=60, cell=127, still_loading=False)
        pair = dict(host=outside, guest=dict(outside))
        self.assertEqual(saves.exterior(pair, [60, 127]), [])
        pair["guest"].update(still_loading=True, cell=128, has_3d=False)
        self.assertEqual(len(saves.exterior(pair)), 3)
        pair["guest"] = dict(outside)
        del pair["guest"]["still_loading"]
        with self.assertRaises(Missing):
            saves.exterior(pair)

    def test_hud_fade_and_input_come_from_one_live_status_per_game(self):
        ctx = InputActions()
        host, guest = Mock(), Mock()
        ctx.game = {"": host, "guest": guest}.__getitem__
        ctx.observe, ctx.wait_for, ctx.failure = self.ctx.observe, wait, TestFailure
        host.read_status.return_value = dict(status(1, 71), menus=["Fader Menu"], kill_camera=False)
        guest.read_status.return_value = dict(status(2, 71), menus=["HUD Menu"], kill_camera=True)
        with self.assertRaisesRegex(TestFailure, "host.*Fader Menu.*guest.*kill_camera"):
            party_save.ready(ctx)
        for game in (host, guest):
            game.read_status.assert_called_once_with(live=True)
            game.read_status.return_value.update(menus=["HUD Menu", "LoadWaitSpinner"], kill_camera=False)
        party_save.ready(ctx)
        guest.read_status.return_value = None
        with self.assertRaises(Inconclusive):
            party_save.ready(ctx)

    def test_continue_cannot_press_enter_on_an_unreadable_selection(self):
        self.ctx.menu_var.side_effect = [0.0, "$New", None]
        with self.assertRaises(Inconclusive):
            solo_save.continue_game(self.ctx)
        self.ctx.tap_key.assert_called_once_with("", DOWN_KEY)
        self.ctx.tap_key.reset_mock()
        self.ctx.menu_var.side_effect = [0.0, "$New", 1.0, "$CONTINUE", "MainConfirm"]
        solo_save.continue_game(self.ctx)
        self.assertEqual(self.ctx.tap_key.call_args_list,
                         [call("", DOWN_KEY), call("", ACTIVATE_KEY), call("", ACTIVATE_KEY)])
        self.ctx.held_a_frame.assert_called_once_with("")

    def test_solo_routes_need_distinct_gold_and_restore_after_native_input(self):
        ctx = self.ctx
        ctx.menus.return_value = {"HUD Menu"}
        ctx.takes_input.return_value = True
        ctx.saves_written.side_effect = lambda path: path.exists
        ctx.player_command.return_value = dict(session=dict(save_refusals={"busy": {"total": 0}}),
                                               line=dict(online=False))
        gold = 25
        loads = []

        def character(request):
            self.assertEqual(request, {"cmd": "character"})
            return dict(ok=True, gold=gold, perks=[[0x0200D83A, 1]], spells=[0x02012CCC])

        def change(who, command):
            nonlocal gold
            self.assertEqual(command, "player.additem f 17")
            gold += 17

        def write(name):
            path = folder / name
            path.write_bytes(b"TESV_SAVEGAME")
            path.with_suffix(".skse").write_bytes(b"SKSE")
            return path

        def journal(who, verify_overwrite=None):
            if verify_overwrite:
                verify_overwrite(2)
                (folder / "Save1.ess").unlink()
                (folder / "Save1.skse").unlink()
                return write("Save2.ess")
            return write("Save1.ess")

        def load(who):
            nonlocal gold
            loads.append(gold)
            gold -= 17

        def key(who, code):
            if code == QUICKSAVE_KEY:
                write("Quicksave0.ess")
            elif code == QUICKLOAD_KEY or code == ACTIVATE_KEY:
                if code == QUICKLOAD_KEY or ctx.held_a_frame.called:
                    load(who)

        def command(who, request):
            if request["cmd"] == "activate":
                write("Autosave0.ess")
            return ctx.player_command.return_value

        ctx.player_command.side_effect = command
        ctx.host.rpc.side_effect = character
        ctx.console_on.side_effect = change
        ctx.journal_new_save.side_effect = journal
        ctx.load_latest_from_menu.side_effect = load
        ctx.tap_key.side_effect = key
        ctx.menu_var.side_effect = [0, "$Continue", "MainConfirm"]
        with TemporaryDirectory() as directory:
            folder = Path(directory)
            with patch.object(native_save, "save_path", return_value=folder / "probe.ess"):
                solo_save.run(ctx)
            self.assertEqual(list(folder.iterdir()), [])
        self.assertEqual(loads, [42, 59, 76, 93])
        self.assertEqual(gold, 76)

    def test_failed_unlink_keeps_the_load_failure_and_cleans_the_other_half(self):
        with TemporaryDirectory() as directory:
            save = Path(directory, "Save1.ess")
            save.write_bytes(b"TESV_SAVEGAME")
            save.with_suffix(".skse").write_bytes(b"SKSE")
            self.ctx.saves_written.return_value = save.exists
            unlink = Path.unlink

            def remove_one(path):
                if path.suffix == ".skse":
                    raise OSError("co-save still open")
                unlink(path)

            with (patch.object(Path, "unlink", remove_one),
                  self.assertRaisesRegex(TestFailure, "wrong load"), ExitStack() as files):
                native_save.own_pair(self.ctx, files, save)
                raise TestFailure("wrong load")
            self.assertFalse(save.exists())
            self.assertEqual([str(e) for e in self.ctx.cleanup_errors], ["co-save still open"])
