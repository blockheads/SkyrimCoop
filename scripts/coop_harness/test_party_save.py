"""Party save checks against temporary folders and harness replies, without Skyrim."""
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import MagicMock, Mock, call, patch

from .actions import party_save, solo_save
from .actions.join import JoinActions
from .checks.saves import PLAYERS, REASONS
from .common import ACTIVATE_KEY, ESCAPE_KEY, JOURNAL_ROOT, JOURNAL_SYSTEM, QUICKLOAD_KEY, QUICKSAVE_KEY, TAB_KEY
from .errors import Inconclusive
from .scenarios.session.party_save import run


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

    def party(self, **state):
        """A party that already joined. Both save folders start empty."""
        with (patch.object(party_save, "empty_folders", return_value=(self.host, self.guest)),
              patch.object(party_save.population, "fresh"), patch.object(party_save, "refusals"), ExitStack() as files):
            party = party_save.PartySaves(self.ctx, files)
            self.addCleanup(files.pop_all().close)
        vars(party).update(state)
        return party

    def test_door_requires_both_players_loaded_in_the_same_exterior_before_and_after_reload(self):
        outside = dict(ok=True, cell_attached=True, cell=127, worldspace=60, still_loading=False, has_3d=True)
        games = {who: Mock() for who in ("host", "guest")}
        self.ctx.game.side_effect = games.__getitem__
        games["host"].rpc.return_value = outside
        guest = games["guest"].rpc
        party = self.party()
        for wrong in (None, dict(ok=False), outside | dict(worldspace=0), outside | dict(cell=0),
                      outside | dict(cell=128), outside | dict(still_loading=True), outside | dict(cell_attached=False)):
            guest.return_value = wrong
            with self.subTest(wrong=wrong), self.assertRaisesRegex(AssertionError, "outside"):
                party.expect_outside_inn()
        guest.return_value = outside
        destination = party.expect_outside_inn()
        self.assertEqual(destination, (60, 127))
        for game in games.values():
            game.rpc.return_value = outside | dict(cell=128)
        with self.assertRaisesRegex(AssertionError, "outside"):
            party.expect_outside_inn(destination)

    def test_both_folders_must_be_separate_and_empty_before_joining(self):
        with patch.object(party_save.native_save, "save_path") as path, patch.object(party_save.arrival, "run") as join:
            path.return_value = self.host / "probe.ess"
            with self.assertRaisesRegex(Inconclusive, "separate"):
                run(self.ctx)
            for folder in (self.guest, self.host):
                orphan = folder / "Quicksave0.SKSE"
                orphan.write_bytes(b"keep")
                path.side_effect = [self.host / "probe.ess", self.guest / "probe.ess"]
                with self.assertRaisesRegex(Inconclusive, "Unexpected save folder"):
                    run(self.ctx)
                self.assertEqual(orphan.read_bytes(), b"keep")
                orphan.unlink()
            join.assert_not_called()

    def test_empty_capture_folder_survives_a_visit_and_a_manual_overwrite(self):
        private = self.host / "SkyrimCoop"
        private.mkdir()
        solo_save.check_folder(self.ctx, self.host, {})
        with ExitStack() as files:
            save = self.write(self.host / "Save1.ess")
            owned = party_save.own(self.ctx, files, self.host, save, "Save", {})
            solo_save.verify_only_save(self.ctx, save, owned, 2)
            (private / "partial.ess").write_bytes(b"keep")
            with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
                solo_save.check_folder(self.ctx, self.host, owned)
            with self.assertRaisesRegex(AssertionError, "Overwrite"):
                solo_save.verify_only_save(self.ctx, save, owned, 2)
        self.assertEqual((private / "partial.ess").read_bytes(), b"keep")

    def test_a_link_to_an_empty_folder_is_never_an_empty_capture_folder(self):
        (self.host / "SkyrimCoop").symlink_to(self.guest, target_is_directory=True)
        with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
            solo_save.check_folder(self.ctx, self.host, {})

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
                solo_save.check_folder(self.ctx, self.host, owned)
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
        self.ctx.log_mark.side_effect = [12, 37, 52]
        party = self.party()
        with patch.object(party_save, "ready"), patch.object(party_save, "log"), \
                patch.object(party_save, "refusals") as check:
            with party.expect_guest_save_refused():
                party.guest_saves_in_journal()
            with party.expect_guest_save_refused():
                party.guest_quicksaves()
            with self.assertRaisesRegex(AssertionError, "Unexpected save folder"), party.expect_guest_save_refused():
                self.write(self.guest / "Quicksave0.ess")
        keys = [ESCAPE_KEY, ACTIVATE_KEY, ACTIVATE_KEY, ESCAPE_KEY, TAB_KEY, QUICKSAVE_KEY]
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("guest", key) for key in keys])
        notice = "Save or load declined: Only the host saves"
        self.assertEqual(self.ctx.expect_logged.call_args_list[:2], [call("guest", notice, n) for n in (12, 37)])
        self.assertEqual(check.call_args_list[:2],
                         [call(self.ctx, guest_saves=n, guest_loads=0) for n in (1, 2)])

    def test_only_the_two_guest_saves_can_be_refused(self):
        seen = {who: {key: dict(total=0, autosaves=0) for key in REASONS} for who in ("host", "guest")}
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

    def test_each_exit_waits_for_its_own_closure_and_the_host_for_its_delete_queue(self):
        host = dict(request="a", port=3333, world=42, transfer=False, state="ready", world_ready=True)
        guest = dict(host, request="b", transfer=True)
        closed = dict(host, active=False, state="disconnected", world=0, pending_deletions=0)
        solo = dict(ok=True, player_id=0, line=dict(online=False), menus=["HUD Menu"], player=dict(has_3d=True))
        alone = dict(solo, player_id=1, line=dict(online=True, sent=4, received=5), session=host, game=dict(players=[]))
        self.ctx.player_command.side_effect = [dict(session=host), dict(session=guest), dict(session=host)]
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
        party = self.party()
        with patch.object(party_save.visit_exit, "log"):
            party.guest_leaves()
            party.stops_hosting()
        self.ctx.type_text.assert_called_once_with("guest", "/leave")
        self.ctx.steam_command.assert_called_once_with("host", "/leave")
        self.assertEqual(self.ctx.game.return_value.rpc.call_count, 8)

    def test_the_guest_must_get_its_own_character_back_outside_a_party(self):
        original = dict(installed=False, name="Ana", gold=3, level=9, race=1, base="inn", base_bytes=50,
                        skills="local", perks=[], spells=[], globals=3, worn=2, favorites=0)
        party = self.party(original=original)
        with patch.object(party_save.visit_exit, "log"):
            self.ctx.player_command.side_effect = [original, dict(player=0, characters=[])]
            party.expect_guest_home()
            for replies in ([dict(original, gold=7)], [original, dict(player=2, characters=[{}])]):
                self.ctx.player_command.side_effect = replies
                with self.subTest(replies=replies), self.assertRaises(AssertionError):
                    party.expect_guest_home()

    def test_rolling_save_replacement_survives_cleanup_and_blocks_the_overwrite(self):
        party = self.party(records={})
        self.ctx.journal_new_save.side_effect = lambda who: self.write(self.host / "Save2.ess")
        manual = party.saves_in_journal()
        self.ctx.journal_new_save.reset_mock(side_effect=True)
        self.ctx.tap_key.side_effect = lambda who, key: self.write(self.host / "Quicksave0.ess")
        quick = party.quicksaves()
        quick.path.write_bytes(b"changed by another writer")
        with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
            party.deletes(quick)
        with self.assertRaisesRegex(AssertionError, "Unexpected save folder"):
            party.overwrites(manual)
        self.ctx.journal_new_save.assert_not_called()
        self.assertEqual(quick.path.read_bytes(), b"changed by another writer")

    def test_a_save_is_wrong_if_the_world_updates_and_inconclusive_without_counters(self):
        start = dict(total=8, vm_missing=0, frozen=0, update_overlaps=0)
        party = self.party()
        for end, error in ((dict(start, total=9), None), (dict(start, total=9, frozen=1), AssertionError),
                           (dict(start, total=9, update_overlaps=1), AssertionError), (start, Inconclusive),
                           (dict(start, total=9, vm_missing=1), Inconclusive), (None, Inconclusive)):
            self.ctx.player_command.side_effect = [dict(updates=start), dict(updates=end)]
            with self.subTest(end=end):
                if error:
                    with self.assertRaises(error), party.expect_no_world_update():
                        pass
                else:
                    with party.expect_no_world_update():
                        pass
        self.ctx.player_command.side_effect = [dict(updates=None)]
        with self.assertRaises(Inconclusive), party.expect_no_world_update():
            self.fail("saved without a starting count")

    def test_a_load_must_reuse_the_verified_save_and_restore_places_and_magic(self):
        characters = {who: dict(position=[10, 0, 0], saved=dict(key=who, level=9, magic="flames")) for who in PLAYERS}
        sync = dict(ahead=1, ahead_bytes=100, reused=True, retried=False, prefix=False, world_bytes=0)
        party = self.party(world=42)
        for transfer, at, magic, error in (
                (sync, [60, 0, 0], "flames", None), (dict(sync, reused=False), [10, 0, 0], "flames", AssertionError),
                (sync, [200, 0, 0], "flames", AssertionError), (sync, [10, 0, 0], "healing", AssertionError),
                (sync, None, "flames", Inconclusive)):
            self.ctx.my_position.return_value = at
            self.ctx.player_record.side_effect = lambda who: dict(key=who, level=9, magic=magic)
            with self.subTest(transfer=transfer, at=at, magic=magic), \
                    patch.object(party_save.join, "_save_sync", return_value=transfer) as read:
                if error:
                    with self.assertRaises(error):
                        party.expect_characters(characters)
                else:
                    party.expect_characters(characters)
                    self.ctx.party_restored.assert_called_once_with(9)
                read.assert_called_once_with(self.ctx, (42, 2))

    def test_solo_load_restores_native_gold_and_keeps_the_guest_before_hosting(self):
        host, guest = dict(id=4, level=1, gold=44), dict(id=7, level=9, gold=73)
        records = dict(host=host, guest=guest)
        saved = party_save.Saved(self.host / "Save3.ess", {}, records, ExitStack())
        self.ctx.menus.return_value = {"HUD Menu"}
        self.ctx.takes_input.return_value = True
        status = dict(line=dict(online=False), session=dict(save_refusals={}))
        for loaded, retained, error in ((51, guest, "solo load"), (44, dict(guest, gold=39), "host party records"),
                                        (44, dict(guest, id=9), "host party records"), (44, guest, None)):
            # The archive still holds the host's gold from the last party.
            archive = dict(player=4, characters=[retained, dict(host, gold=25)])
            party = self.party(records=dict(host=dict(host, gold=51), guest=guest))
            self.ctx.host.rpc.return_value = dict(ok=True, gold=loaded)
            self.ctx.player_command.side_effect = [status, archive]
            with self.subTest(loaded=loaded, retained=retained):
                if error:
                    with self.assertRaisesRegex(AssertionError, error):
                        party.expect_solo_restored(saved)
                else:
                    party.expect_solo_restored(saved)
                    self.assertEqual(party.records, records)

    def test_rejoin_uses_the_host_key_and_checks_the_installed_guest(self):
        host, guest = dict(id=4, level=1, gold=44), dict(id=0xF0123456789ABCDE, level=9, gold=73)
        archive = dict(player=4, characters=[guest, host])
        character = dict(installed=True, name="Ana", level=9, gold=73, race=1, base="guest", base_bytes=50,
                         skills="visit", perks=[1], spells=[2], globals=3, worn=2, favorites=0)
        party = self.party(records=dict(host=host, guest=guest), world=41)
        for world in (41, 0):
            self.ctx.start_session.return_value = dict(world=world)
            with self.assertRaisesRegex(AssertionError, "new host world"):
                party.hosts_again()
        self.ctx.start_session.return_value = dict(world=42)
        party.hosts_again()
        self.ctx.player_command.return_value = dict(player=4, characters=[host])
        with self.assertRaisesRegex(AssertionError, "host party records"):
            party.expect_guest_kept()

        key = "f0123456789abcde"
        kept = dict(kind="kept", key=key, level=9, name="Ana")
        self.assertIs(party.guest_rejoins(character), self.ctx.joins_picking.return_value)
        self.ctx.joins_picking.assert_called_once_with("returns from the solo overwrite", "kept", name="Ana", key=key)
        with self.assertRaisesRegex(AssertionError, "retained guest"):
            party.expect_rejoined(character, [dict(kept, kind="mine"), dict(kept, level=1)])

        self.ctx.menus.return_value = {"HUD Menu"}
        self.ctx.takes_input.return_value = True
        offered = [dict(kept, kind="mine"), kept]
        with (patch.object(party_save.native_save, "wait_world", return_value=42), patch.object(party_save, "refusals"),
              patch.object(party_save.arrival, "healthy") as healthy, patch.object(party_save.visit_exit, "log")):
            self.ctx.player_command.side_effect = [dict(character, skills="solo")]
            with self.assertRaisesRegex(AssertionError, "installed=True"):
                party.expect_rejoined(character, offered)
            healthy.assert_not_called()
            self.ctx.player_command.side_effect = [character, host, guest, archive]
            party.expect_rejoined(character, offered)
            healthy.assert_called_once_with(self.ctx)


class FakeGames:
    """Both games as the scenario sees them: gold, levels, the host's archive and the files it writes."""

    def __init__(self, folder, fault=""):
        self.folder, self.fault = folder, fault
        self.players = {"host": dict(id=4, level=1, gold=25), "guest": dict(id=7, level=9, gold=73)}
        self.away = None
        self.world, self.number, self.online = 1, 0, True
        self.archive, self.saved, self.loads = None, {}, []
        self.refused = {who: {reason: dict(total=0, autosaves=0) for reason in REASONS} for who in PLAYERS}
        self.remember()

    def remember(self):
        if self.online:
            self.archive = {who: dict(row) for who, row in self.players.items()}

    def command(self, who, request):
        who = who or "host"
        self.remember()
        match request["cmd"]:
            case "character":
                return dict(self.players[who], name="Ana")
            case "save_records":
                return dict(player=4, characters=[dict(row) for row in self.archive.values()])
            case "status":
                return dict(line=dict(online=self.online), session=dict(save_refusals=self.refused[who]))
            case "memory_sites":
                return dict(updates=dict(total=len(self.saved) + 1, frozen=0, vm_missing=0, update_overlaps=0))
            case "activate":
                return self.write("Autosave0.ess")

    def give(self, who, line):
        self.players[who]["gold"] += int(line.rsplit(" ", 1)[1])

    def write(self, name):
        self.remember()
        path = PartySave.write(self.folder / name)
        self.saved[path] = {who: dict(row) for who, row in self.archive.items()} | {"host": dict(self.players["host"])}
        return path

    def journal(self, who, *, verify_overwrite=None, only_new=False):
        if who == "guest":
            self.refused["guest"]["guest_save"]["total"] += 1
            return None
        old = []
        if verify_overwrite:
            verify_overwrite(2)
            old = list(self.folder.iterdir())
            if self.fault == "early delete":
                old.pop().unlink()
        self.number += 1
        path = self.write(f"Save{self.number}.ess")
        for previous in old:
            previous.unlink()
        if self.fault == "guest lost" and not self.online:
            self.saved[path]["guest"]["gold"] = 0
        return path

    def key(self, who, code):
        if who == "guest":
            self.refused["guest"]["guest_save"]["total"] += 1
        elif code == QUICKSAVE_KEY:
            self.write("Quicksave0.ess")
        elif code == QUICKLOAD_KEY:
            self.load(self.folder / "Quicksave0.ess")

    def menu_load(self, who, row=0):
        newest = [path for path in reversed(self.saved) if path.exists()]
        self.load(newest[0 if self.fault == "newest row" else row])

    def load(self, path):
        self.loads.append(path.name)
        saved = {who: dict(row) for who, row in self.saved[path].items()}
        self.archive, self.players = saved, {who: dict(row) for who, row in saved.items()}
        self.world += 1

    def by_name(self, *args, **kwargs):
        for request in ("guest_save", "guest_load"):
            self.refused["guest"][request]["total"] += 1
        self.world += 1
        return self.world

    def wait_world(self, ctx, previous=0):
        assert self.world != previous, "still in the previous world"
        return self.world

    def stop(self, who, text):
        self.remember()
        self.online = False

    def host(self, *args, **kwargs):
        self.online = True
        self.world += 1
        return dict(world=self.world)


class PartySaveRun(unittest.TestCase):
    """The whole scenario, with the steps other modules test replaced by their result."""

    def play(self, fault=""):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        folders = {who: Path(temp.name, who) for who in PLAYERS}
        for folder in folders.values():
            folder.mkdir()
        games = self.games = FakeGames(folders["host"], fault)
        ctx = self.ctx = MagicMock(failure=AssertionError, cleanup_errors=[])
        ctx.wait_for.side_effect = PartySave.observe
        ctx.saves_written.side_effect = lambda path: path.exists
        ctx.player_command.side_effect = games.command
        ctx.console_on.side_effect = games.give
        ctx.journal_new_save.side_effect = games.journal
        ctx.journal_load_list.side_effect = lambda who: dict(rows=[
            dict(text="Inn", fileNum=float(games.number - (fault == "stale row")))])
        ctx.tap_key.side_effect = games.key
        ctx.load_latest_from_menu.side_effect = games.menu_load
        ctx.start_session.side_effect = games.host
        ctx.steam_command.side_effect = games.stop
        ctx.host.rpc.side_effect = lambda request: dict(ok=True, gold=games.players["host"]["gold"])
        ctx.game.return_value.rpc.return_value = dict(ok=True, cell_attached=True, cell=127, worldspace=60,
                                                      still_loading=False, has_3d=True)
        ctx.joins_picking.side_effect = lambda what, kind, name, key: [dict(kind=kind, key=key, name=name, level=9)]
        ctx.player_record.side_effect = lambda who: dict(level=games.players[who]["level"])
        ctx.my_position.return_value = [1, 2, 3]
        characters = {who: dict(position=[1, 2, 3], saved=dict(level=row["level"]))
                      for who, row in games.players.items()}
        sync = dict(ahead=1, ahead_bytes=100, reused=True, retried=False, prefix=False, world_bytes=0)
        replaced = (
            (party_save.arrival, dict(run=Mock(return_value=games.players), healthy=Mock())),
            (party_save.population, dict(fresh=Mock())),
            (party_save.native_save, dict(
                save_path=lambda ctx, who, name: folders[who] / f"{name}.ess", wait_world=games.wait_world,
                native_difficulty=Mock(return_value=2), require_difficulty=Mock(), separate_players=Mock(),
                round_trip=Mock(side_effect=games.by_name))),
            (party_save.solo_save, dict(controls=Mock(return_value=dict(menus=["HUD Menu"], input=True)))),
            (party_save.visit_exit, dict(leave=Mock(), wait_status=Mock(), same_character=Mock(), solo_records=Mock())),
            (party_save.join, dict(prepare_party=Mock(return_value=characters), _save_sync=Mock(return_value=sync))),
            (party_save, dict(log=Mock())))
        with ExitStack() as patches:
            for module, names in replaced:
                patches.enter_context(patch.multiple(module, **names))
            run(ctx)
        self.assertEqual([list(folder.iterdir()) for folder in folders.values()], [[], []])
        self.assertEqual(ctx.cleanup_errors, [])

    def test_each_save_is_loaded_once_by_its_own_route(self):
        self.play()
        self.assertEqual(self.games.loads, ["Quicksave0.ess", "Save1.ess", "Save2.ess", "Autosave0.ess", "Save3.ess"])
        self.assertEqual(self.games.refused["guest"]["guest_save"]["total"], 4)
        self.ctx.party_restored.assert_called_once_with(9)

    def test_overwrite_keeps_both_old_files_until_both_replacements_exist(self):
        with self.assertRaisesRegex(AssertionError, "overwrite order"):
            self.play("early delete")

    def test_overwrite_updates_the_journal_row(self):
        with self.assertRaisesRegex(AssertionError, "Journal replacement"):
            self.play("stale row")

    def test_loading_the_newest_row_instead_of_the_chosen_one_fails(self):
        with self.assertRaisesRegex(AssertionError, "native players match"):
            self.play("newest row")
        self.assertEqual(self.games.loads, ["Quicksave0.ess", "Quicksave0.ess"])

    def test_a_solo_overwrite_that_drops_the_guest_fails_before_the_rejoin(self):
        with self.assertRaisesRegex(AssertionError, "host party records"):
            self.play("guest lost")
        self.ctx.joins_picking.assert_not_called()


if __name__ == "__main__":
    unittest.main()
