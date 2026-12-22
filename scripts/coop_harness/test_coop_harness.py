"""Harness controls, native save observations and file ownership, without running Skyrim."""
import ast
import io
import json
import re
import tempfile
import unittest
from contextlib import ExitStack, redirect_stderr
from pathlib import Path
from unittest.mock import Mock, call, patch

from . import controls, runner
from .actions import Actions, repro
from .actions.join import JoinActions
from .common import ENTER_KEY, SAVE_REFUSAL
from .registry import Registry
from .errors import Inconclusive, TestFailure
from .game import READ_COMMANDS, SCHEDULE
from .reporting import Reporting
from .actions import knowledge, native_save, native_tools, solo_save, visits
from .actions.party_panel import PartyList
from .scenarios.session import party_panel
from .runtime import Runtime
from .session import Session
from .utilities import machine_reading


def observe(label, predicate, timeout, **kwargs):
    result = predicate()
    if not result:
        raise AssertionError(label)
    return result


class FlowVerdicts(unittest.TestCase):
    def test_soak_distinguishes_new_inconclusive_runs_from_confirmed_failures(self):
        ctx = Session()
        self.addCleanup(ctx.close)
        cases = [dict(name="ride", result="INCONCLUSIVE (setup: no ride)"),
                 dict(name="arrive", result="FAIL (missing copy)"), dict(name="take", result="PASS")]
        summary = ctx.soak_summary([dict(index=1, scenarios=cases)], [])
        self.assertEqual(summary["first_failures"], ["arrive"])
        self.assertEqual(summary["first_inconclusive"], ["ride"])
        self.assertIn("inconclusive", ctx.soak_summary_line(summary))

    def test_known_violation_takes_priority_over_missing_evidence_in_any_order(self):
        absent = ("setup", Inconclusive("wrong cell"))
        bug = ("postcheck", TestFailure("copy drifted"))
        error = ("trace", ValueError("bad sample"))
        result = runner.FlowResult("ride", 0, [], False, {})
        self.assertEqual(result.text, "PASS")
        result.failures = [absent, error]
        self.assertEqual(result.text, "INCONCLUSIVE (setup: wrong cell | trace: bad sample)")
        for entries in ([absent, error, bug], [bug, error, absent]):
            result.failures = entries
            self.assertEqual(result.verdict, "FAIL")
            self.assertIn("copy drifted", result.text)
            self.assertIn("bad sample", result.text)

    def test_restoring_by_load_can_leave_the_reboot_to_the_caller(self):
        ctx = Mock(restart_duo=Mock(return_value={"booted": {}}), settle_baseline=Mock(return_value=[]))
        ctx.save_file.return_value.exists.return_value = True
        ctx.retry.side_effect = TestFailure("no load")
        with patch.object(runner, "log"):
            self.assertEqual(runner.Runner.restore_baseline(ctx, set(), reboot=False),
                             (None, "loading the baseline save failed: no load"))
            ctx.restart_duo.assert_not_called()
            self.assertEqual(runner.Runner.restore_baseline(ctx, set()), ({"booted": {}}, "duo booted again"))
            ctx.retry.side_effect = None
            ctx.check_world.return_value = {"Door": {"open": "1 vs 0"}}
            self.assertEqual(runner.Runner.restore_baseline(ctx, set(), reboot=False)[0], None)
            self.assertEqual(runner.Runner.restore_baseline(ctx, {("Door", "open")}, reboot=False),
                             ({"Door": {"open": "1 vs 0"}}, "baseline save loaded"))

    def test_the_shared_pair_is_in_history(self):
        ctx = Session()
        self.addCleanup(ctx.close)
        ctx.fold_local_history = Mock()
        ctx.git_head = Mock(return_value="topic")
        ctx.registry = Registry()
        ctx.registry.add("ride", [], Mock(), doc="ride")
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "history.jsonl"
            ctx.history_path = Mock(return_value=path)
            ctx.record_flow_history(runner.FlowResult("ride", 1, [], True, {}))
            ctx.record_flow_history(runner.FlowResult("ride", 1, [], True, {}, pair={"use": 3, "next": {}}))
            plain, shared = map(json.loads, path.read_text().splitlines())
        self.assertNotIn("pair_use", plain)
        self.assertEqual((shared["pair_use"], shared["pair"]), (3, {"use": 3, "next": {}}))

    def test_missing_evidence_is_not_a_pass_in_history(self):
        ctx = Session()
        self.addCleanup(ctx.close)
        ctx.fold_local_history = Mock()
        ctx.git_head = Mock(return_value="topic")
        ctx.registry = Registry()
        ctx.registry.add("ride", [], Mock(), fixture="loaded", cell="Riverwood", doc="ride")
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "history.jsonl"
            ctx.history_path = Mock(return_value=path)
            ctx.record_flow_history(runner.FlowResult("ride", 1, [("setup", Inconclusive("wrong cell"))], False, {}))
            entry = json.loads(path.read_text())
        self.assertFalse(entry["passed"])
        self.assertEqual(entry["verdict"], "INCONCLUSIVE")
        self.assertEqual(entry["fixture"], "loaded")


class RenderedSession(unittest.TestCase):
    def setUp(self):
        self.ctx = Actions()
        self.ctx.failure = AssertionError
        self.ctx.wait_for = observe
        self.games = {"": Mock(), "client": Mock()}
        self.ctx.game = self.games.__getitem__
        self.views = {}
        for instance, name, other in (("", "Rin & Bo", "Björn"), ("client", "Björn", "Rin & Bo")):
            host = instance == "client"
            player = dict(name=other, host=host, level=17, health=0.8)
            copy = dict(other_player=True, has_3d=True, identity=dict(name=other))
            self.games[instance].read_status.return_value = dict(game=dict(players=[player]), actors={"41": copy})
            member = dict(name=other.replace("&", "&amp;"), badge="Host" if host else "", level="Level 17",
                          mood="moods/really-happy.png", away=False, dead=False)
            self.views[instance] = dict(open=False, draft="", members=[member], lines=[])

            def reply(request, instance=instance, name=name):
                if request["cmd"] == "player_record":
                    return dict(ok=True, record=dict(name=name))
                self.assertEqual(request["cmd"], "session_ui")
                page = self.views[instance]
                return dict(ok=True, request=request["request"], **page, party=[row["name"] for row in page["members"]],
                            system=[row["text"] for row in page["lines"] if row["system"]])

            self.games[instance].rpc.side_effect = reply

    def test_party_panel_requires_visible_badge_name_and_the_right_health_face(self):
        self.ctx.party_panel_lists_the_other("now")
        view = self.views["client"]
        row, = view["members"]
        for change in (dict(badge=""), dict(name="Björn"), dict(mood=""), dict(mood="moods/neutral.png"),
                       dict(away=True), dict(dead=True)):
            view["members"] = [dict(row, **change)]
            with self.subTest(change=change), self.assertRaisesRegex(AssertionError, "party panel"):
                self.ctx.party_panel_lists_the_other("now")
        view["members"] = [row]
        self.views[""]["members"][0]["badge"] = "Host"
        with self.assertRaisesRegex(AssertionError, "party panel"):
            self.ctx.party_panel_lists_the_other("now")

    def test_level_comes_from_the_rendered_row_even_when_the_roster_is_current(self):
        self.ctx.party_panel_shows_level("client", 17, "now")
        view = self.views["client"]
        row, = view["members"]
        for members in ([], [row, row], [dict(row, level="Level 1")], [dict(row, level="")]):
            view["members"] = members
            with self.subTest(members=members), self.assertRaisesRegex(AssertionError, "level 17"):
                self.ctx.party_panel_shows_level("client", 17, "now")

    def test_names_need_positive_panel_evidence_on_both_games(self):
        names = self.ctx.party_names()
        self.assertEqual(names["guest"]["party_panel"], ["Rin & Bo"])
        self.assertEqual(self.ctx.party_names_wrong(names), [])
        for label in ("host", "guest"):
            for visible in ([], ["Wrong"]):
                changed = dict(names, **{label: dict(names[label], party_panel=visible)})
                with self.subTest(label=label, visible=visible):
                    self.assertIn(f"{label}'s party panel", " ".join(self.ctx.party_names_wrong(changed)))

    def test_chat_uses_the_rendered_draft_and_only_the_named_players_line(self):
        line = dict(speaker="Rin &amp; Bo:", text="&lt;Hi&gt; &amp;amp;", system=False, perished=False)
        view = self.views["client"]
        view.update(open=True, draft="A &amp; B", lines=[line])
        self.assertTrue(self.ctx.chat("client")["open"])
        self.assertEqual(self.ctx.chat("client")["draft"], "A & B")
        self.assertTrue(self.ctx.chat_has("client", "Rin & Bo", "<Hi> &amp;"))
        for change in (dict(speaker="Björn:"), dict(speaker=""), dict(system=True), dict(perished=True)):
            view["lines"] = [dict(line, **change)]
            with self.subTest(change=change):
                self.assertFalse(self.ctx.chat_has("client", "Rin & Bo", "<Hi> &amp;"))

    def test_journal_requires_a_new_system_line_even_if_a_player_types_the_refusal(self):
        ctx = self.ctx
        ctx.takes_input = Mock(return_value=True)
        view = self.views["client"]
        notice = dict(speaker="OnlineHost:", text=SAVE_REFUSAL, system=True, perished=False)
        view["lines"] = [notice]
        ctx.tap_key = lambda game, key: self.views[game].update(open=key == ENTER_KEY)
        before = ctx.system_chat("client")
        view["lines"].append(dict(notice, system=False, speaker="Björn:"))
        with self.assertRaisesRegex(AssertionError, "journal"):
            visits.guest_chat(ctx, "journal", before, SAVE_REFUSAL)
        view["lines"].append(notice)
        visits.guest_chat(ctx, "journal", before, SAVE_REFUSAL)

    def test_an_empty_panel_cannot_be_excused_by_matching_copies_and_rosters(self):
        self.views["client"]["members"] = []
        wrong = self.ctx.party_names_wrong(self.ctx.party_names())
        self.assertEqual(len(wrong), 1)
        self.assertIn("guest's party panel", wrong[0])

    def test_a_quiet_panel_may_fade_but_a_wrong_visible_name_never_passes(self):
        row = self.views["client"]["members"].pop()
        self.ctx.expect_names_agree(seconds=0, panels=("host",))
        self.views["client"]["members"] = [dict(row, name="Previous host")]
        with self.assertRaisesRegex(AssertionError, "guest's party panel"):
            self.ctx.expect_names_agree(seconds=0, panels=("host",))

    def test_the_idle_panel_fixture_restores_health_even_on_a_failed_read(self):
        ctx = Mock(failure=AssertionError, wait_for=observe)
        ctx.game_state.side_effect = [dict(level=10)] * 2 + [dict(players=[dict(health=h)]) for h in (1, .8, 1, .8)]
        ctx.player_health.return_value = 100
        ctx.party_panel_lists_the_other.side_effect = AssertionError("no rendered row")
        with self.assertRaisesRegex(AssertionError, "no rendered row"):
            party_panel.run(ctx)
        for game in ("", "client"):
            self.assertEqual([c for c in ctx.console_on.call_args_list if c.args[0] == game],
                             [call(game, "player.damageav health 20"), call(game, "player.restoreav health 20")])
        ctx.reload_games.assert_not_called()

    def test_a_stale_roster_cannot_satisfy_the_health_change(self):
        ctx = Mock(failure=AssertionError, wait_for=observe)
        ctx.game_state.return_value = dict(level=10, players=[dict(health=1)])
        ctx.player_health.return_value = 100
        with self.assertRaisesRegex(AssertionError, "health"):
            party_panel.run(ctx)
        ctx.party_panel_lists_the_other.assert_not_called()
        ctx.reload_games.assert_not_called()

    def test_a_level_change_cannot_replace_the_copy_before_the_label_appears(self):
        ctx = Mock(failure=AssertionError, wait_for=observe)
        levels = {"": 10, "client": 12}
        ctx.game_state.side_effect = lambda game: dict(level=levels[game])
        ctx.player_copy.side_effect = lambda game: 41 if levels["client"] == 12 else 42

        def advance(game, command):
            self.assertEqual(command, "player.advlevel")
            levels[game] += 1

        ctx.console_on.side_effect = advance
        party = PartyList(ctx)
        party.levels_up("guest")
        with self.assertRaisesRegex(AssertionError, "replaced"):
            party.expect_copy_levels_up("guest")

    def test_cancelled_chat_cannot_echo_only_on_the_typers_screen(self):
        ctx = Mock(failure=AssertionError, wait_for=observe)
        ctx.my_position.return_value = [0, 0, 0]
        ctx.player_record.return_value = dict(name="Björn")
        spoken = dict(speaker="Björn:", text="Hello", system=False, perished=False)
        draft = dict(spoken, text=native_tools.DRAFT)
        ctx.chat.side_effect = lambda who: dict(lines=[spoken, draft] if who == "guest" else [spoken])
        with self.assertRaisesRegex(AssertionError, "abandoned"):
            native_tools.say_to_party(ctx, "guest", "Hello")
        ctx.say.assert_called_once_with("guest", "Hello")


class NativeSave(unittest.TestCase):
    def test_reload_needs_the_setting_in_both_native_and_party_state(self):
        self.ctx.difficulty = Mock(return_value=0)
        status = {"game": {"party_difficulty": 0}}
        self.ctx.player_command.side_effect = [status, status]
        native_save.require_difficulty(self.ctx, 0)
        for records in ([{}, status], [status, {}], [status, {"game": {"party_difficulty": 2}}]):
            self.ctx.player_command.side_effect = records
            with self.assertRaises(AssertionError):
                native_save.require_difficulty(self.ctx, 0)
        self.ctx.difficulty.return_value = 1
        self.ctx.player_command.side_effect = [status, status]
        with self.assertRaises(AssertionError):
            native_save.require_difficulty(self.ctx, 0)

    def test_a_guest_reset_to_the_host_or_a_missing_coordinate_cannot_prove_a_reload(self):
        positions = dict(host=[55, 3, 4], guest=[510, 45, -1])
        self.assertTrue(native_save.at_saved_places(positions, dict(positions, guest=[490, 40, 0])))
        for guest in (positions["host"], [510, 45], None, [510, 45, -105]):
            self.assertFalse(native_save.at_saved_places(positions, dict(positions, guest=guest)))

    def test_the_guest_must_move_outside_reload_tolerance_on_both_copies(self):
        saved = [510, 45, -1]
        other = [55, 3, 4]
        self.ctx.player_rests = Mock(side_effect=[other, saved, other, saved])
        with patch.object(native_save.population, "observe") as observe_copies:
            with self.assertRaises(Inconclusive):
                native_save.separate_players(self.ctx, away_from=saved)
            observe_copies.assert_not_called()
            self.ctx.player_rests.side_effect = [saved, other]
            moved = native_save.separate_players(self.ctx, away_from=saved)
            self.assertEqual(moved["guest"], other)
            observe_copies.assert_called_once()

    def test_a_known_reload_must_use_verified_data_and_send_zero_world_bytes(self):
        counters = dict(ahead=1, ahead_bytes=48731, world_bytes=0, reused=True, retried=False, prefix=False)
        self.ctx.player_command.return_value = {"game": {"save_sync": counters}}
        native_save.require_reuse(self.ctx)
        for expected, changes in (
            (AssertionError, [dict(world_bytes=1), dict(retried=True), dict(prefix=True), dict(reused=False)]),
            (Inconclusive, [dict(world_bytes=False), dict(reused=1), dict(prefix=None), dict(ahead_bytes=None), dict(ahead=-1)]),
        ):
            for change in changes:
                self.ctx.player_command.return_value = {"game": {"save_sync": dict(counters, **change)}}
                with self.subTest(change=change), self.assertRaises(expected):
                    native_save.require_reuse(self.ctx)

        del counters["prefix"]
        for game in ({"save_sync": counters}, None, "loading"):
            self.ctx.player_command.return_value = {"game": game}
            with self.subTest(game=game), self.assertRaises(Inconclusive):
                native_save.require_reuse(self.ctx)

    def test_a_temporary_copy_cannot_come_back_as_a_local_actor(self):
        previous = dict(mode="copy", form=0xFF000830, handle=193, base_form=0xFF00082F)
        local = dict(previous, mode="local")
        self.assertEqual(native_save.same_spawn(previous, [local]), local)
        for change in (dict(handle=211), dict(form=0xFF000940), dict(base_form=0xFF000931), dict(mode="copy")):
            self.assertIsNone(native_save.same_spawn(previous, [dict(local, **change)]))

    def setUp(self):
        self.ctx = Reporting()
        self.ctx.wait_for = observe
        self.ctx.failure = AssertionError
        self.ctx.player_command = Mock()
        self.ctx.console_on = Mock()
        self.ctx.system_chat = Mock(return_value=[])
        self.ctx.saves_written = Mock()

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

    def test_refusal_needs_a_new_line_on_the_guest_only(self):
        reason = "Only the host saves"
        self.ctx.log_mark = Mock(return_value=3)
        self.ctx.expect_logged = Mock(return_value=reason)
        for guest, host, accepted in (([reason], [], False), ([reason, reason], [reason], False),
                                      ([reason, reason], [], True)):
            with self.subTest(guest=guest, host=host), patch.object(native_save, "log"):
                chats = {"client": [reason], "": []}
                self.ctx.system_chat.side_effect = chats.__getitem__
                self.ctx.console_on.side_effect = lambda *_: chats.update({"client": guest, "": host})
                if accepted:
                    native_save.refused(self.ctx, "save sample", reason)
                else:
                    with self.assertRaises(AssertionError):
                        native_save.refused(self.ctx, "save sample", reason)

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
            with self.assertRaisesRegex(Inconclusive, "expected Skyrim"):
                native_save.save_path(self.ctx, "host", "sample")
            with patch.object(knowledge, "WINDOWS", False):
                self.ctx.player_command.reset_mock()
                with self.assertRaisesRegex(Inconclusive, "expected Skyrim"):
                    with knowledge.undiscovered(self.ctx):
                        self.fail("used a redirected save folder")
                self.ctx.player_command.assert_called_once_with("host", {"cmd": "save_folder"})

    def test_either_existing_half_in_either_folder_blocks_the_save(self):
        with tempfile.TemporaryDirectory() as root, ExitStack() as files:
            host, guest = self.paths(root)
            for path in (host, guest):
                for suffix in (".ess", ".SKSE"):
                    existing = path.with_suffix(suffix)
                    existing.write_bytes(b"keep")
                    with self.assertRaisesRegex(Inconclusive, "unused save name"):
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
        actions.wait_for = observe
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
                with self.assertRaises(Inconclusive if rows is None else AssertionError):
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


HARNESS = Path(__file__).resolve().parents[2] / "Code/harness/TestHarness"


def native_commands():
    commands = set()
    for source in [HARNESS / "TestHarness.cpp", *(HARNESS / "Play").glob("*.cpp")]:
        content = source.read_text(encoding="utf-8")
        commands.update(re.findall(r'\b(?:aCommand|command|aName)\s*[!=]=\s*"(\w+)"', content))
    return commands


def requested_commands(source):
    tree = ast.parse(source.read_text(encoding="utf-8"), filename=str(source))
    # The local line-delay ownership check takes a request-shaped argument but never sends it.
    local = {call.args[0] for call in ast.walk(tree) if isinstance(call, ast.Call) and call.args
             and isinstance(call.func, ast.Attribute) and call.func.attr == "check_duo_held"}
    for node in ast.walk(tree):
        if isinstance(node, ast.Dict) and node not in local:
            for key, value in zip(node.keys, node.values):
                if isinstance(key, ast.Constant) and key.value == "cmd" and isinstance(value, ast.Constant):
                    yield value.value, node.lineno
        elif isinstance(node, ast.Call) and isinstance(node.func, ast.Name):
            if node.func.id == "dict" and node not in local:
                for arg in node.keywords:
                    if arg.arg == "cmd" and isinstance(arg.value, ast.Constant):
                        yield arg.value.value, node.lineno
            if node.func.id == "_session_sample" and len(node.args) >= 3 and isinstance(node.args[2], ast.Constant):
                yield node.args[2].value, node.lineno


class HarnessControls(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        for game in self.ctx.games:
            game._rpc = Mock()
        self.start = controls.mark(self.ctx)
        self.log = io.StringIO()
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(redirect_stderr(self.log))
        self.folder = Path(stack.enter_context(tempfile.TemporaryDirectory()))

    def test_health_bar_distinguishes_no_target_from_no_hud_read(self):
        def once(label, predicate, timeout, *, explain=None):
            if not predicate():
                raise TestFailure(explain() if explain else label)

        self.ctx.wait_for = once
        self.ctx.local_player = Mock(side_effect=[{}, {"enemy_health_target": 0}, {"enemy_health_target": 42}])
        with self.assertRaises(Inconclusive):
            self.ctx.health_bar_shows("client", 42)
        with self.assertRaisesRegex(TestFailure, "target 0"):
            self.ctx.health_bar_shows("client", 42)
        self.ctx.health_bar_shows("client", 42)
        self.assertEqual(self.ctx.local_player.call_count, 3)

    def test_dispatch_literals_have_a_native_policy(self):
        # No second command table in Python. A new literal in a dispatch group needs a native classification.
        commands = native_commands()
        self.assertIn("store", commands)
        # The crime action of the same name cannot serve ingredient and enchantment requests.
        self.assertIn("knowledge", commands)
        self.assertIn("knowledge", READ_COMMANDS)
        labels = set(re.findall(r'"(\w+)"', (HARNESS / "CommandUse.h").read_text(encoding="utf-8")))
        self.assertEqual(commands - labels, set())

    def test_harness_command_literals_have_native_dispatch(self):
        # A CommandUse label alone does not implement a command.
        folder = Path(__file__).resolve().parent
        commands = native_commands()
        missing = [f"{path.relative_to(folder)}:{line} {cmd}"
                   for path in sorted(folder.rglob("*.py")) if not path.name.startswith("test_")
                   for cmd, line in requested_commands(path) if cmd not in commands]
        self.assertEqual(missing, [])

    def test_repro_menu_steps_verify_the_requested_game_and_report_refusal(self):
        ctx = self.ctx
        ctx.menu = Mock()
        ctx.run_step("@show Journal Menu", _game=ctx.guest)
        ctx.menu.assert_called_once_with("client", "Journal Menu", show=True)
        ctx.menu.side_effect = AssertionError("menu still open")
        with self.assertRaisesRegex(AssertionError, "menu still open"):
            ctx.run_step("@hide ContainerMenu", _game=ctx.host)
        ctx.menu.assert_called_with("", "ContainerMenu", show=False)
        for game in ctx.games:
            game._rpc.assert_not_called()

    def test_direct_and_wrapped_calls_preserve_the_reply_and_record_the_actual_route(self):
        host, guest = self.ctx.games
        read = dict(ok=True, harness=dict(route="observation", staging=False))
        staged = dict(ok=True, queued=True, harness=dict(route="fixture", staging=True))
        discarded = dict(staged, queued=False)
        host._rpc.side_effect = [read, staged, discarded]
        guest._rpc.return_value = dict(ok=False, error="not ready", harness=dict(route="engine", staging=True))
        self.assertIs(host.rpc({"cmd": "trainings"}), read)
        self.assertIs(host.rpc({"cmd": "store", "container": 77, "harness": read["harness"]}), staged)
        self.assertIs(self.ctx.player_command("", {"cmd": "store", "container": 0}), discarded)
        self.assertFalse(guest.rpc({"cmd": "papyrus_call", "player_action": True})["ok"])
        used = controls.evidence(self.ctx, self.start)
        self.assertEqual(used["observation"], 1)
        self.assertEqual(used["input"], 0)
        self.assertCountEqual(used["staging"], [
            dict(game="host", route="fixture", cmd="store", count=2, result="ok"),
            dict(game="client", route="engine", cmd="papyrus_call", count=1, result="refused")])
        self.assertIn("[staging] host store via fixture", self.log.getvalue())
        self.assertIn("client papyrus_call via engine (refused)", self.log.getvalue())
        self.assertNotIn("trainings", self.log.getvalue())

    def test_scheduled_delivery_keeps_input_identity_and_only_counts_submission_once(self):
        press = dict(route="input", staging=False)
        read = dict(route="observation", staging=False)
        self.ctx.host._rpc.side_effect = [dict(ok=True, queued=5, harness=press),
                                          dict(ok=True, done=False, harness=read),
                                          dict(ok=True, done=True, frame=12, late_ms=1, harness=read,
                                               result={"ok": False, "error": "world changed"})]
        with patch.multiple(SCHEDULE, create=True, at=0.0, offsets={"": 0}, landed=None):
            reply = self.ctx.host.rpc({"cmd": "key", "scan": 1})
        self.assertEqual(reply, {"ok": False, "error": "world changed", "harness": press})
        self.assertEqual(controls.evidence(self.ctx, self.start),
                         dict(input=1, observation=2, staging=[], unclassified=[]))

    def test_missing_or_old_replies_do_not_claim_a_read_and_a_file_write_only_claims_submission(self):
        game = self.ctx.guest
        game.control = self.folder
        game._rpc.side_effect = [{"ok": True}, {"ok": False, "harness": {"route": "unclassified"}}]
        self.ctx.wait_for = Mock(side_effect=TimeoutError)
        with self.assertRaises(TimeoutError):
            self.ctx.run_console("private", _game=game)
        self.assertRegex((self.folder / "console.txt").read_text(), r"^\w{12} private\n$")
        game.rpc({"cmd": "old"})
        game.rpc({"cmd": "future"})
        used = controls.evidence(self.ctx, self.start)
        self.assertEqual(used["observation"], 0)
        self.assertEqual(used["staging"], [dict(game="client", cmd="console.txt", route="file", count=1, result="written")])
        self.assertCountEqual([row["cmd"] for row in used["unclassified"]], ["old", "future"])
        self.assertNotIn("private", self.log.getvalue() + json.dumps(used))

    def test_a_console_line_without_an_answer_fails_and_is_never_sent_twice(self):
        game = self.ctx.guest
        game.control = self.folder
        (self.folder / "rpc.json").touch()
        for reply, reason in ((None, "no answer"), ({"ok": False, "error": "busy"}, "busy")):
            game._rpc.reset_mock()
            game._rpc.return_value = reply
            with self.subTest(reason), self.assertRaisesRegex(TestFailure, reason):
                self.ctx.run_console("player.additem f 1", _game=game)
            game._rpc.assert_called_once_with({"cmd": "console", "line": "player.additem f 1"}, 10)
        self.assertFalse((self.folder / "console.txt").exists())

    def test_a_console_line_returns_what_it_printed_and_fails_on_an_error_of_its_own(self):
        game = self.ctx.guest
        game.control = self.folder
        (self.folder / "rpc.json").touch()
        game._rpc.return_value = {"ok": True, "output": ["GetItemCount >> 1.00"]}
        self.assertEqual(self.ctx.run_console("C2CE8.getitemcount f", _game=game), ["GetItemCount >> 1.00"])
        game._rpc.assert_called_once_with({"cmd": "console", "line": "getitemcount f", "target": 0xC2CE8}, 10)
        game._rpc.return_value = {"ok": True, "output": ["Syntax error."]}
        with self.assertRaisesRegex(TestFailure, "Syntax error"):
            self.ctx.run_console("C2CE8.getitemcount", _game=game)

    def test_failure_evidence_precedes_cleanup_and_flow_history_includes_it(self):
        ctx = self.ctx
        ctx.host._rpc.side_effect = [dict(ok=True, harness=dict(route="fixture", staging=True)),
                                     dict(ok=True, harness=dict(route="console", staging=True))]

        def fail(session):
            session.host.rpc({"cmd": "place"})
            raise session.failure("lost copy")

        ctx.registry = Registry()
        ctx.registry.add("visit", [], fail, doc="visit")
        ctx.new_run_dir = lambda kind: Path(temp)
        ctx.collect_logs = Mock()
        ctx.trail_marks = Mock(return_value={})
        ctx.check_copy_waits = Mock()
        for game in ctx.games:
            game.read_status = Mock(return_value={"player_id": 1})
        for name in ("lock_order_reports", "check_dialogue_trace", "replay_refusals_mark", "replay_refusals_line",
                     "check_world", "fold_local_history", "git_head"):
            setattr(ctx, name, Mock(return_value=""))

        def cleanup():
            ctx.host.rpc({"cmd": "console"})
            return []

        ctx.settle_baseline = cleanup
        machine = dict(mem_available_kb=12, swap_used_kb=34)
        with tempfile.TemporaryDirectory() as temp, patch.object(runner, "TEST_HOME", Path(temp)), \
                patch.object(runner, "machine_reading", return_value=machine):
            ctx.history_path = Mock(return_value=Path(temp) / "history.jsonl")
            ctx.host.control = Path(temp)
            ctx.lock_order_reports.return_value = {}
            result = ctx.run_flow("visit", set(), watch_graphs=False)
            ctx.record_flow_history(result)
            failure = json.loads(next(Path(temp).rglob("at-failure.json")).read_text())
            history = json.loads(ctx.history_path().read_text())
        self.assertFalse(history["passed"])
        self.assertEqual(history["verdict"], "FAIL")
        # The machine's memory is kept beside the failure and is no part of the verdict's record.
        self.assertEqual(failure["machine"], machine)
        self.assertNotIn("machine", history)
        self.assertEqual([row["cmd"] for row in failure["controls"]["staging"]], ["place"])
        self.assertCountEqual([row["cmd"] for row in history["controls"]["staging"]], ["place", "console"])

    def test_machine_reading_keeps_memory_pressure_available_memory_and_swap_in_use(self):
        with tempfile.TemporaryDirectory() as temp:
            proc = Path(temp)
            self.assertEqual(machine_reading(proc), {})
            (proc / "pressure").mkdir()
            (proc / "pressure" / "memory").write_text("some avg10=41.50 avg60=12.25 avg300=3.00 total=1020089252\n"
                                                      "full avg10=38.00 avg60=10.00 avg300=2.50 total=927438726\n")
            (proc / "meminfo").write_text("MemTotal:       32693300 kB\nMemFree:          500000 kB\n"
                                          "MemAvailable:    9056508 kB\nSwapTotal:      20970996 kB\n"
                                          "SwapFree:          41648 kB\n")
            reading = machine_reading(proc)
            self.assertEqual(reading["memory_pressure"]["some"], dict(avg10=41.5, avg60=12.25, avg300=3.0, total_us=1020089252))
            self.assertEqual(reading["memory_pressure"]["full"]["avg10"], 38.0)
            self.assertEqual({name: value for name, value in reading.items() if name != "memory_pressure"},
                             dict(mem_total_kb=32693300, mem_available_kb=9056508, swap_total_kb=20970996,
                                  swap_used_kb=20929348))
            # A file that does not read as expected leaves its fields out and never raises.
            (proc / "pressure" / "memory").write_text("some avg10=oops\n")
            (proc / "meminfo").write_text("MemTotal: 1 kB\n")
            self.assertEqual(machine_reading(proc), {})

    def test_export_marks_setup_inside_a_composite_without_carrying_it_into_the_next_call(self):
        ctx = self.ctx
        ctx.booted_save = Mock(return_value=None)
        ctx.REPRO_SCENE = [{"npcs": []}]
        with tempfile.TemporaryDirectory() as temp, patch.object(repro, "RECORDINGS", Path(temp)):
            path = Path(ctx.record_start("press"))
            ctx.host._rpc.return_value = dict(ok=True, harness=dict(route="fixture", staging=True))
            ctx.host.rpc({"cmd": "aim_swing"})
            ctx.guest._rpc.return_value = dict(ok=True, harness=dict(route="input", staging=False))
            ctx.guest.rpc({"cmd": "mouse"})
            ctx.record_call("act", {"game": "guest", "spec": {}}, True)
            ctx.guest.rpc({"cmd": "key"})
            ctx.record_call("press", {"game": "guest", "key": "e"}, True)
            entries = [json.loads(line) for line in path.read_text().splitlines()]
        self.assertTrue(entries[0]["setup"])
        self.assertEqual(entries[1]["controls"]["input"], 1)
        self.assertEqual(entries[2]["controls"], dict(input=1, observation=0, staging=[], unclassified=[]))
        text = repro.export_scenario(entries, "press", "setup and input", [])
        self.assertIn("staging=1 (aim_swing)\n        ctx.act(", text)
        self.assertEqual(text.count("Recorded controls"), 1)
        self.assertIn("ctx.hold_key(", text)
