"""Party save checks against temporary folders and harness replies, without Skyrim."""
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.join import JoinActions
from .common import ACTIVATE_KEY, ESCAPE_KEY, JOURNAL_ROOT, JOURNAL_SYSTEM, QUICKSAVE_KEY, TAB_KEY
from .errors import Inconclusive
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

    def test_door_requires_both_players_loaded_in_the_same_exterior_before_and_after_reload(self):
        outside = dict(ok=True, cell_attached=True, cell=127, worldspace=60, still_loading=False, has_3d=True)
        games = {who: Mock() for who in ("host", "guest")}
        self.ctx.game.side_effect = games.__getitem__
        games["host"].rpc.return_value = outside
        guest = games["guest"].rpc
        for wrong in (None, dict(ok=False), outside | dict(worldspace=0), outside | dict(cell=0),
                      outside | dict(cell=128), outside | dict(still_loading=True), outside | dict(cell_attached=False)):
            guest.return_value = wrong
            with self.subTest(wrong=wrong), self.assertRaisesRegex(AssertionError, "outside"):
                party_save.outside_inn(self.ctx)
        guest.return_value = outside
        destination = party_save.outside_inn(self.ctx)
        self.assertEqual(destination, (60, 127))
        for game in games.values():
            game.rpc.return_value = outside | dict(cell=128)
        with self.assertRaisesRegex(AssertionError, "outside"):
            party_save.outside_inn(self.ctx, destination)

    def test_both_folders_must_be_separate_and_empty_before_joining(self):
        with patch.object(party_save.native_save, "save_path") as path, patch.object(party_save.arrival, "run") as join:
            path.return_value = self.host / "probe.ess"
            with self.assertRaisesRegex(Inconclusive, "separate"):
                party_save.run(self.ctx)
            for folder in (self.guest, self.host):
                orphan = folder / "Quicksave0.SKSE"
                orphan.write_bytes(b"keep")
                path.side_effect = [self.host / "probe.ess", self.guest / "probe.ess"]
                with self.assertRaisesRegex(Inconclusive, "Unexpected save folder"):
                    party_save.run(self.ctx)
                self.assertEqual(orphan.read_bytes(), b"keep")
                orphan.unlink()
            join.assert_not_called()

    def test_empty_capture_folder_survives_a_visit_and_a_manual_overwrite(self):
        private = self.host / "SkyrimCoop"
        private.mkdir()
        party_save.check_folder(self.ctx, self.host, {})
        with ExitStack() as files:
            save = self.write(self.host / "Save1.ess")
            owned = party_save.own(self.ctx, files, self.host, save, "Save", {})
            party_save.solo_save.verify_only_save(self.ctx, save, owned, 2)
            (private / "partial.ess").write_bytes(b"keep")
            with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
                party_save.check_folder(self.ctx, self.host, owned)
            with self.assertRaisesRegex(AssertionError, "Overwrite"):
                party_save.solo_save.verify_only_save(self.ctx, save, owned, 2)
        self.assertEqual((private / "partial.ess").read_bytes(), b"keep")

    def test_a_link_to_an_empty_folder_is_never_an_empty_capture_folder(self):
        (self.host / "SkyrimCoop").symlink_to(self.guest, target_is_directory=True)
        with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
            party_save.check_folder(self.ctx, self.host, {})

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
        self.ctx.takes_input.return_value = True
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
            with self.assertRaises(Inconclusive):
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

    def test_end_visit_waits_for_the_empty_roster_and_offline_host_delete_queue(self):
        host = dict(request="a", port=3333, world=42, transfer=False, state="ready", world_ready=True)
        guest = dict(host, request="b", transfer=True)
        closed = dict(host, active=False, state="disconnected", world=0, pending_deletions=0)
        solo = dict(ok=True, player_id=0, line=dict(online=False), menus=["HUD Menu"], player=dict(has_3d=True))
        alone = dict(solo, player_id=1, line=dict(online=True, sent=4, received=5), session=host, game=dict(players=[]))
        original = dict(installed=False, name="Ana", gold=3, level=9, race=1, base="inn", base_bytes=50,
                        skills="local", perks=[], spells=[], globals=3, worn=2, favorites=0)
        self.ctx.player_command.side_effect = [dict(session=host), dict(session=guest), original,
                                               dict(player=0, characters=[])]
        self.ctx.log_mark.side_effect = [10, 20]
        self.ctx.menus.return_value = {"HUD Menu"}
        self.ctx.takes_input.return_value = True
        self.ctx.game.return_value.rpc.side_effect = [
            dict(solo, session=dict(closed, request="b")), dict(lines=[dict(seq=10, text="Local session closed: ")]),
            dict(alone, game=dict(players=[{"name": "Ana"}])), alone,
            dict(solo, session=dict(closed, active=True)), dict(solo, session=dict(closed, pending_deletions=1)),
            dict(solo, session=closed), dict(lines=[dict(seq=20, text="Local session closed: ")])]

        def poll(label, observe, timeout, **kwargs):
            for _ in range(3):
                if result := observe():
                    return result
            self.fail(label)

        self.ctx.wait_for.side_effect = poll
        with patch.object(party_save.visit_exit, "log"):
            party_save.end_visit(self.ctx, original)
        self.ctx.type_text.assert_called_once_with("guest", "/leave")
        self.ctx.steam_command.assert_called_once_with("host", "/leave")
        self.assertEqual(self.ctx.game.return_value.rpc.call_count, 8)

    def test_rolling_save_replacement_survives_cleanup_and_blocks_the_solo_prompt(self):
        with ExitStack() as files:
            manual = self.write(self.host / "Save2.ess")
            pair = party_save.own(self.ctx, files, self.host, manual, "Save", {})
            with ExitStack() as rolling:
                quick = self.write(self.host / "Quicksave0.ess")
                party_save.own(self.ctx, rolling, self.host, quick, "Quicksave", pair)
                quick.write_bytes(b"changed by another writer")
            with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
                party_save.overwrite(self.ctx, files, manual, pair)
            self.ctx.journal_new_save.assert_not_called()
        self.assertEqual(quick.read_bytes(), b"changed by another writer")

    def test_solo_overwrite_restores_native_gold_and_keeps_the_guest_before_hosting(self):
        host = dict(id=4, level=1, gold=25)
        guest = dict(id=7, level=9, gold=73)
        records = dict(host=host, guest=guest)
        manual = self.host / "Save2.ess"
        replacement = self.host / "Save3.ess"
        self.ctx.menus.return_value = {"HUD Menu"}
        self.ctx.takes_input.return_value = True

        def write(instance, *, verify_overwrite):
            verify_overwrite(2)
            manual.unlink()
            manual.with_suffix(".skse").unlink()
            return self.write(replacement)

        self.ctx.journal_new_save.side_effect = write
        status = dict(line=dict(online=False), session=dict(save_refusals={}))
        for loaded, retained, error in ((51, guest, "solo load"), (44, dict(guest, gold=39), "host party records"),
                                         (44, dict(guest, id=9), "host party records"), (44, guest, None)):
            with self.subTest(loaded=loaded, retained=retained), ExitStack() as files:
                pair = party_save.own(self.ctx, files, self.host, self.write(manual), "Save", {})
                self.ctx.host.rpc.return_value = dict(ok=True, gold=loaded)
                self.ctx.player_command.side_effect = [dict(gold=44), dict(gold=51), status,
                                                       dict(player=4, characters=[retained, host])]
                if error:
                    with self.assertRaisesRegex(AssertionError, error):
                        party_save.solo_overwrite(self.ctx, files, manual, pair, records)
                else:
                    final, saved = party_save.solo_overwrite(self.ctx, files, manual, pair, records)
                    self.assertEqual(set(final), {replacement, replacement.with_suffix(".skse")})
                    self.assertEqual(saved, dict(host=dict(host, gold=44), guest=guest))
        self.assertFalse(list(self.host.iterdir()))

    def test_rejoin_uses_the_host_key_and_checks_the_installed_guest(self):
        host = dict(id=4, level=1, gold=44)
        guest = dict(id=0xF0123456789ABCDE, level=9, gold=73)
        records = dict(host=host, guest=guest)
        archive = dict(player=4, characters=[guest, host])
        retained = dict(installed=True, name="Ana", level=9, gold=73, race=1, base="guest", base_bytes=50,
                        skills="visit", perks=[1], spells=[2], globals=3, worn=2, favorites=0)
        self.ctx.start_session.return_value = dict(world=42)
        self.ctx.player_command.return_value = dict(player=4, characters=[host])
        with self.assertRaisesRegex(AssertionError, "host party records"):
            party_save.rejoin(self.ctx, 41, records, retained)
        self.ctx.joins_picking.assert_not_called()

        key = "f0123456789abcde"
        kept = dict(kind="kept", key=key, level=9, name="Ana")
        self.ctx.player_command.return_value = archive
        self.ctx.joins_picking.return_value = [dict(kept, kind="mine"), dict(kept, level=1)]
        with self.assertRaisesRegex(AssertionError, "retained guest"):
            party_save.rejoin(self.ctx, 41, records, retained)

        self.ctx.joins_picking.return_value = [dict(kept, kind="mine"), kept]
        self.ctx.menus.return_value = {"HUD Menu"}
        self.ctx.takes_input.return_value = True
        with (patch.object(party_save.native_save, "wait_world", return_value=42),
              patch.object(party_save.arrival, "healthy") as healthy, patch.object(party_save.visit_exit, "log")):
            self.ctx.player_command.side_effect = [archive, dict(retained, skills="solo")]
            with self.assertRaisesRegex(AssertionError, "installed=True"):
                party_save.rejoin(self.ctx, 41, records, retained)
            healthy.assert_not_called()
            self.ctx.player_command.side_effect = [archive, retained, host, guest, archive]
            party_save.rejoin(self.ctx, 41, records, retained)
            self.ctx.joins_picking.assert_called_with("returns from the solo overwrite", "kept", name="Ana", key=key)
            healthy.assert_called_once_with(self.ctx)
