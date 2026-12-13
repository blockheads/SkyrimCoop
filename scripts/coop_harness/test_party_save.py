"""Party save checks against temporary folders and harness replies, without Skyrim."""
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.join import JoinActions
from .common import ACTIVATE_KEY, ESCAPE_KEY, JOURNAL_ROOT, JOURNAL_SYSTEM, QUICKSAVE_KEY, TAB_KEY
from .scenarios import party_save


class PartySave(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock()
        self.ctx.failure = AssertionError
        self.ctx.wait_for.side_effect = self.observe
        self.ctx.saves_written.side_effect = lambda path: path.exists
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.host, self.guest = (Path(temp.name, name) for name in ("host", "guest"))
        for folder in (self.host, self.guest):
            folder.mkdir()

    @staticmethod
    def observe(label, predicate, timeout, **kwargs):
        result = predicate()
        if not result:
            raise AssertionError(label)
        return result

    @staticmethod
    def write(path):
        path.write_bytes(b"TESV_SAVEGAME")
        path.with_suffix(".skse").write_bytes(b"SKSE")
        return path

    def test_both_folders_must_be_separate_and_empty_before_joining(self):
        with patch.object(party_save.native_save, "save_path") as path, patch.object(party_save.arrival, "run") as join:
            path.return_value = self.host / "probe.ess"
            with self.assertRaisesRegex(AssertionError, "separate"):
                party_save.run(self.ctx)
            for folder in (self.guest, self.host):
                orphan = folder / "Quicksave0.SKSE"
                orphan.write_bytes(b"keep")
                path.side_effect = [self.host / "probe.ess", self.guest / "probe.ess"]
                with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
                    party_save.run(self.ctx)
                self.assertEqual(orphan.read_bytes(), b"keep")
                orphan.unlink()
            join.assert_not_called()

    def test_wrong_folder_wrong_kind_and_ambiguous_writes_are_never_claimed(self):
        outside = self.write(self.guest / "Quicksave0.ess")
        quick = self.write(self.host / "Quicksave0.ess")
        other = self.write(self.host / "Quicksave1.ess")
        for path, kind in ((outside, "Quicksave"), (quick, "Autosave"), (quick, "Quicksave")):
            with ExitStack() as files, self.assertRaises(AssertionError):
                party_save.own(self.ctx, files, self.host, path, kind, {})
        for path in (outside, quick, other):
            self.assertTrue(path.exists())
            self.assertTrue(path.with_suffix(".skse").exists())

    def test_prior_pairs_stay_protected_and_cleanup_spares_a_replacement(self):
        with ExitStack() as files:
            manual = self.write(self.host / "Save1.ess")
            owned = party_save.own(self.ctx, files, self.host, manual, "Save", {})
            quick = self.write(self.host / "Quicksave0.ess")
            owned = party_save.own(self.ctx, files, self.host, quick, "Quicksave", owned)
            replacement = self.host / "incoming"
            replacement.write_bytes(b"keep")
            replacement.replace(manual)
            with self.assertRaisesRegex(AssertionError, "changed"):
                party_save.check_folder(self.ctx, self.host, owned)
        self.assertEqual(list(self.host.iterdir()), [manual])
        self.assertEqual(manual.read_bytes(), b"keep")

    def guest_journal(self, rows):
        fields = {
            JOURNAL_ROOT + ".iCurrentTab": 2,
            JOURNAL_SYSTEM + "CategoryList.selectedIndex": 0,
            JOURNAL_SYSTEM + "CategoryList.entryList.0.text": "$SAVE",
            JOURNAL_SYSTEM + "SaveLoadListHolder.List_mc.entryList.length": rows,
            JOURNAL_SYSTEM + "SaveLoadListHolder.List_mc.selectedIndex": 0,
        }
        states = iter([1, 1, 0, 0])
        self.ctx.save_file.return_value = self.guest / "menus.ess"
        self.ctx.journal_new_save.side_effect = lambda who, **kw: JoinActions.journal_new_save(self.ctx, who, **kw)

        def value(who, menu, field):
            self.assertEqual((who, menu), ("guest", "Journal Menu"))
            return next(states) if field == JOURNAL_SYSTEM + "iCurrentState" else fields[field]

        self.ctx.menu_var.side_effect = value
        self.ctx.menus.side_effect = lambda who: (
            set() if call(who, TAB_KEY) in self.ctx.tap_key.call_args_list else {"Journal Menu"})

    def test_guest_must_see_only_new_save_before_selecting_it(self):
        self.guest_journal(2)
        with self.assertRaisesRegex(AssertionError, "only New Save"):
            self.ctx.journal_new_save("guest", only_new=True)
        self.assertEqual(self.ctx.tap_key.call_args_list.count(call("guest", ACTIVATE_KEY)), 1)

    def test_each_guest_key_needs_its_own_log_and_count(self):
        self.guest_journal(1)
        self.ctx.log_mark.side_effect = [12, 37]
        with patch.object(party_save, "ready"), patch.object(party_save, "refusals") as check:
            party_save.guest_refusals(self.ctx, self.guest)
        keys = [ESCAPE_KEY, ACTIVATE_KEY, ACTIVATE_KEY, ESCAPE_KEY, TAB_KEY, QUICKSAVE_KEY]
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("guest", key) for key in keys])
        notice = "Save or load declined: Only the host saves"
        self.assertEqual(self.ctx.expect_logged.call_args_list, [call("guest", notice, 12), call("guest", notice, 37)])
        self.assertEqual(check.call_args_list, [call(self.ctx, 1), call(self.ctx, 2)])

    def test_only_the_two_guest_saves_can_be_refused(self):
        seen = {who: {key: dict(total=0, autosaves=0) for key in party_save.REASONS} for who in ("host", "guest")}
        seen["guest"]["guest_save"]["total"] = 2
        self.ctx.player_command.side_effect = lambda who, request: {"session": {"save_refusals": seen[who]}}
        with patch.object(party_save, "log"):
            party_save.refusals(self.ctx, 2)
            for who, reasons in seen.items():
                for reason, counts in reasons.items():
                    for field in ("total", "autosaves"):
                        with self.subTest(who=who, reason=reason, field=field):
                            counts[field] += 1
                            with self.assertRaises(AssertionError):
                                party_save.refusals(self.ctx, 2)
                            counts[field] -= 1
            del seen["host"]["unsettled"]
            with self.assertRaises(AssertionError):
                party_save.refusals(self.ctx, 2)

    def test_a_native_rollback_also_needs_the_saved_guest_in_the_archive(self):
        players = {"host": dict(id=4, level=1, gold=25), "guest": dict(id=7, level=9, gold=73)}
        for guest in (players["guest"], dict(players["guest"], id=8), dict(players["guest"], gold=79)):
            self.ctx.player_command.side_effect = [
                players["host"], players["guest"], {"player": 4, "characters": [guest, players["host"]]}]
            if guest == players["guest"]:
                self.assertEqual(party_save.confirm(self.ctx, players), players)
            else:
                with self.assertRaisesRegex(AssertionError, "host party records"):
                    party_save.confirm(self.ctx, players)
