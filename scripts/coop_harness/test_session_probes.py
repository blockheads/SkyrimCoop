"""Admission and save observations without running Skyrim."""
import tempfile
import unittest
from contextlib import ExitStack, nullcontext
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions import Actions, join as join_actions
from .actions.join import JoinActions
from .common import BODY_CATEGORY, ENTER_KEY, ESCAPE_KEY, NEW_CHARACTER_NAME, QUICKSAVE_KEY, RACE_MENU
from .scenarios import join


def observe(label, predicate, timeout, **kwargs):
    for _ in range(6):
        if result := predicate():
            return result
    raise AssertionError(label)


class SaveProbes(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=AssertionError)
        self.ctx.wait_for.side_effect = observe
        self.identity = dict(character="0BADF00D", modded=True, game_modded=True)
        self.reuse = dict(outcome="joined", world=42, from_store=True, retried=False, payload_bytes=0)

    def test_system_chat_reads_the_matching_rendered_lines_in_order(self):
        ctx = Actions()
        ctx.game = Mock()
        ctx.game_state = Mock(return_value={})
        ctx.wait_for = observe
        line = join.LOAD_REFUSAL.replace("'", "&#39;")
        ctx.game.return_value.rpc.side_effect = [
            dict(ok=True, request=17, pending=True),
            dict(ok=True, request=17, open=False, draft="", party=["Rin"], system=[line, "A &amp; B", line])]
        with patch.object(join_actions.time, "monotonic_ns", return_value=17):
            self.assertEqual(ctx.system_chat("client"), [join.LOAD_REFUSAL, "A & B", join.LOAD_REFUSAL])
        ctx.game.assert_called_once_with("client")
        self.assertEqual(ctx.game.return_value.rpc.call_args_list, [call(dict(cmd="session_ui", request=17))] * 2)
        ctx.game_state.assert_not_called()

    def test_guest_chat_waits_for_open_history_and_a_new_refusal_after_scroll(self):
        ctx = self.ctx
        closed = dict(open=False, system=[])
        before = [join.LOAD_REFUSAL, "joined"]
        after = ["joined", join.LOAD_REFUSAL]
        ctx.session_ui.side_effect = [closed, closed, dict(open=True, system=before),
                                      dict(open=True, system=after), dict(open=True, system=after), closed]
        self.assertEqual(join._guest_chat(ctx, "quickload", before, join.LOAD_REFUSAL), after)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", ENTER_KEY), call("client", ESCAPE_KEY)])
        ctx.player_command.assert_not_called()

    def test_expired_closed_chat_cannot_hide_a_second_autosave_notice(self):
        ctx = self.ctx
        closed = dict(open=False, system=[])
        before = [join.SAVE_REFUSAL] * 3
        for lines in (before + [join.SAVE_REFUSAL], []):
            history = dict(open=True, system=lines)
            ctx.session_ui.side_effect = [closed, history, history, closed]
            ctx.tap_key.reset_mock()
            with self.subTest(lines=lines), self.assertRaisesRegex(AssertionError, "second door"):
                join._guest_chat(ctx, "second door", before, join.SAVE_REFUSAL, expected=0)
            self.assertEqual(ctx.tap_key.call_args_list, [call("client", ENTER_KEY), call("client", ESCAPE_KEY)])

    def test_stale_chat_alone_cannot_explain_a_new_save(self):
        ctx = self.ctx
        closed = dict(open=False, system=[])
        history = dict(open=True, system=[join.SAVE_REFUSAL])
        ctx.session_ui.side_effect = [closed, *([history] * 7), closed]
        with self.assertRaisesRegex(AssertionError, "quicksave"):
            join._guest_chat(ctx, "quicksave", history["system"], join.SAVE_REFUSAL)
        ctx.tap_key.assert_called_with("client", ESCAPE_KEY)
        ctx.player_command.assert_not_called()

    def test_catalogue_ids_and_flags_are_read_without_a_setter(self):
        ctx = self.ctx
        ctx.player_command.side_effect = [dict(characters=[0xBADF00D, 0, 0xBADF00D]),
                                          dict(character=0, modded=False, game_modded=True)]
        self.assertEqual(JoinActions.scan_saves(ctx, ""), dict(characters=["00000000", "0BADF00D"]))
        self.assertEqual(JoinActions.current_character(ctx, ""), dict(self.identity, character="00000000", modded=False))
        self.assertEqual(ctx.player_command.call_args_list, [
            call("", {"cmd": "scan_saves"}), call("", {"cmd": "current_character"})])

    def test_scan_waits_for_the_worker_even_after_the_files_appear(self):
        ctx = self.ctx
        ctx.player_command.side_effect = [dict(pending=True), dict(characters=[1, 2])]
        self.assertEqual(JoinActions.scan_saves(ctx, ""), dict(characters=["00000001", "00000002"]))
        self.assertEqual(ctx.player_command.call_args_list, [call("", {"cmd": "scan_saves"})] * 2)

    def test_f5_waits_for_its_own_save_even_when_an_autosave_appears_first(self):
        ctx = self.ctx
        ctx.game.return_value.my_games = Path("prefix")
        quick = "Quicksave0_0BADF00D_1_QASmoke.ess"
        old = {"Quicksave0_old.ess"}
        earlier = old | {"Autosave1_0BADF00D_1_QASmoke.ess"}
        ctx.save_files.side_effect = [old, earlier, earlier | {quick}]
        ctx.saves_written.return_value = lambda: True
        path = JoinActions.make_host_quicksave(ctx)
        self.assertEqual(path, Path("prefix/Saves") / quick)
        ctx.saves_written.assert_called_once_with(path)

    def test_ambiguous_f5_output_is_not_adopted_for_cleanup(self):
        ctx = self.ctx
        ctx.save_files.side_effect = [set(), {"Quicksave0_one.ess", "Quicksave0_two.ess"}]
        with self.assertRaisesRegex(AssertionError, "Multiple new quicksaves"):
            JoinActions.make_host_quicksave(ctx)
        ctx.saves_written.assert_not_called()

    def test_host_journal_needs_current_saves_both_playthroughs_and_show_all(self):
        ctx = self.ctx
        ids = [self.identity["character"], "0C0FFEE0"]
        complete = dict(saves=1, rows=ids + ["FFFFFFFF"])
        ctx.scan_saves.return_value = dict(characters=ids)
        ctx.saves_written.side_effect = lambda path: path.exists
        with tempfile.TemporaryDirectory() as folder:
            quick = Path(folder, "Quicksave0_0BADF00D_1_QASmoke.ess")
            other = Path(folder, "Save900.ess")
            unrelated = Path(folder, "Autosave1.ess")
            unrelated.write_bytes(b"keep")
            ctx.make_host_quicksave.return_value = quick
            for listing in (complete, dict(complete, saves=0), dict(complete, rows=ids),
                            dict(complete, rows=[ids[0], "FFFFFFFF"])):
                ctx.journal_character_rows.return_value = listing
                quick.write_bytes(b"TESV_SAVEGAME")
                quick.with_suffix(".skse").write_bytes(b"SKSE")
                with self.subTest(listing=listing), ExitStack() as files:
                    visit = nullcontext((self.identity, files))
                    files.enter_context(patch.object(join, "host_playthrough", return_value=visit))
                    files.enter_context(patch.object(join.native_save, "save_path", return_value=other))
                    if listing != complete:
                        files.enter_context(self.assertRaisesRegex(AssertionError, "Host Load"))
                    join.scenario_host_quicksaves_after_loading_unflagged_save(ctx)
                self.assertEqual(list(Path(folder).iterdir()), [unrelated])
                self.assertEqual(unrelated.read_bytes(), b"keep")

    def test_no_missing_ids_or_flags_are_interpreted_as_qasmoke(self):
        for reply in ({}, {"character": 0, "modded": True}, {"character": False, "modded": 0, "game_modded": False}):
            self.ctx.player_command.return_value = reply
            with self.assertRaises(AssertionError):
                JoinActions.current_character(self.ctx, "")
        for ids in (None, [False], [-1], [2**32]):
            self.ctx.player_command.return_value = dict(characters=ids)
            with self.assertRaises(AssertionError):
                JoinActions.scan_saves(self.ctx, "")

    def test_requires_new_world_and_verified_cache_hit_without_retry(self):
        for change in (dict(world=41), dict(outcome="loading"), dict(from_store=False), dict(retried=True),
                       dict(payload_bytes=False), dict(payload_bytes=10)):
            self.ctx.player_command.return_value = dict(game=dict(join=dict(timings=dict(self.reuse, **change))))
            with self.subTest(change=change), self.assertRaises(AssertionError):
                join._require_reused(self.ctx, 42)

    def test_a_load_keeps_the_actual_guest_seat_after_rejoining(self):
        ctx = self.ctx

        def status(seat, world, transfer=True):
            return dict(player_id=seat, player=dict(has_3d=True), line=dict(online=True),
                        session=dict(world_ready=True, state="ready", world=world, transfer=transfer))

        ctx.host.rpc.side_effect = [status(1, 41), status(1, 42), status(1, 42), status(1, 42), status(1, 43)]
        ctx.guest.rpc.side_effect = [status(7, 41), status(7, 41), status(7, 42, False), status(7, 42), status(8, 43)]
        self.assertEqual(join._party_visit(ctx, (41, 7)), (42, 7))
        with self.assertRaisesRegex(AssertionError, "changed seat"):
            join._party_visit(ctx, (42, 7))

    def test_unsafe_unflagged_load_restores_through_another_load_before_f5(self):
        ctx = self.ctx
        before = dict(self.identity, character="00000000", modded=False)
        ctx.current_character.side_effect = [before, dict(self.identity, modded=False), before]
        ctx.wait_for.side_effect = lambda label, predicate, timeout: self.assertTrue(predicate())
        ctx.player_command.side_effect = [dict(game=dict(join=dict(ahead=3))),
                                          dict(game=dict(join=dict(ahead=4))),
                                          dict(game=dict(join=dict(timings=self.reuse)))]
        with ExitStack() as stack:
            wait = stack.enter_context(patch.object(join, "_party_visit", side_effect=[(41, 7), (42, 7), (43, 7)]))
            stack.enter_context(patch.object(join.native_save, "save_path", side_effect=[Path("other.ess"), Path("own.ess")]))
            stack.enter_context(patch.object(join.native_save, "checkpoint"))
            with self.assertRaisesRegex(AssertionError, "Unsafe save character"):
                join.scenario_host_quicksaves_after_loading_unflagged_save(ctx)
        self.assertEqual(wait.call_args_list, [call(ctx), call(ctx, (41, 7)), call(ctx, (42, 7))])
        self.assertEqual(ctx.console_on.call_args_list, [call("", "load other"), call("", "load own")])
        ctx.make_host_quicksave.assert_not_called()

    def test_guest_f5_requires_the_restored_solo_items_and_safe_original_character(self):
        kept = dict(key="1234", items={"0:F": 12})
        solo = dict(items={"0:F": 17, "0:A": 3})
        unflagged = dict(self.identity, modded=False)
        for items, restored, error in (
                (kept, self.identity, "solo inventory"),
                (solo, unflagged, "Unsafe save character"),
                (solo, dict(self.identity, character="00000000"), "Unsafe save character"),
                (solo, dict(self.identity, character="0000002A"), "Unsafe save character"),
                (solo, self.identity, None)):
            with self.subTest(items=items, restored=restored), tempfile.TemporaryDirectory() as prefix:
                folder = Path(prefix, "Saves")
                folder.mkdir()
                unrelated = folder / "Save22_0000002A_1_Other.ess"
                unrelated.write_bytes(b"keep")

                def write_pair(stem):
                    (folder / (stem + ".ess")).write_bytes(b"TESV_SAVEGAME")
                    (folder / (stem + ".skse")).write_bytes(b"SKSE")

                ctx = Mock(failure=AssertionError)
                ctx.wait_for.side_effect = observe
                ctx.game.return_value.my_games = Path(prefix)
                menu = dict(menus=["Main Menu"], player_id=0, session=dict(world_ready=False))
                ctx.guest.read_status.side_effect = [{}, menu]
                ctx.takes_input.return_value = True
                ctx.player_record.side_effect = [kept, dict(items={}), solo, solo, kept, items]
                ctx.current_character.side_effect = [unflagged, restored]
                ctx.console_on.side_effect = lambda who, cmd: write_pair(cmd[5:]) if cmd.startswith("save ") else None
                ctx.save_files.side_effect = lambda who: {p.name for p in folder.glob("*.ess")}
                ctx.saves_written.side_effect = lambda path: path.exists
                ctx.make_quicksave.side_effect = lambda who: JoinActions.make_quicksave(ctx, who)
                ctx.press_key.side_effect = lambda *args, **kwargs: write_pair("Quicksave0_0BADF00D_1_QASmoke")
                ctx.journal_character_rows.return_value = dict(saves=1, rows=["0BADF00D", "FFFFFFFF"])
                with ExitStack() as stack:
                    stack.enter_context(patch.object(join.native_save, "save_path",
                                                     side_effect=lambda c, who, name: folder / (name + ".ess")))
                    start = stack.enter_context(patch.object(join, "_solo_from_menu"))
                    if error:
                        stack.enter_context(self.assertRaisesRegex(AssertionError, error))
                    join.scenario_guest_quicksaves_after_loading_unflagged_save(ctx)
                self.assertTrue(start.call_args.args[2].startswith("load Save904_0BADF00D_0_"))
                ctx.disconnect_client.assert_called_once_with()
                ctx.quit_to_main_menu.assert_called_once_with("guest")
                self.assertEqual([c.kwargs["key"] for c in ctx.joins_picking.call_args_list], ["1234", "1234"])
                if error:
                    ctx.press_key.assert_not_called()
                else:
                    self.assertEqual(ctx.press_key.call_args.args, ("guest", QUICKSAVE_KEY))
                    ctx.journal_character_rows.assert_called_once_with("guest")
                self.assertEqual(list(folder.iterdir()), [unrelated])
                self.assertEqual(unrelated.read_bytes(), b"keep")

    def test_guest_never_uses_an_existing_playthrough_for_the_unflagged_fixture(self):
        with tempfile.TemporaryDirectory() as folder:
            orphan = Path(folder, "Quicksave0_0badf00d_1_QASmoke.skse")
            orphan.write_bytes(b"keep")
            with patch.object(join.native_save, "save_path", return_value=Path(folder, "new.ess")):
                with self.assertRaisesRegex(AssertionError, "already has files"):
                    join.scenario_guest_quicksaves_after_loading_unflagged_save(self.ctx)
            self.ctx.guest_leaves_to_main_menu.assert_not_called()
            self.ctx.console_on.assert_not_called()
            self.assertEqual(orphan.read_bytes(), b"keep")


def steam_games():
    room = dict(lobby=830, owner=100)
    host = dict(id=100, name="Host", session=dict(room, state="hosting"), in_party=True,
                join=dict(state="hosting", visible=False), world=28, player_id=1,
                players=[dict(name="Rinara", player_id=3, host=False, account=300, key="0000000000000033", health=1.0)],
                copies=[dict(player_id=3, form=0xFF000077, ready=True)])
    guest = dict(id=300, name="A Friend", session=dict(room, state="connected"), in_party=True,
                 join=dict(state="joined", visible=False), installed=True, world=28, player_id=3,
                 players=[dict(name="Prisoner", player_id=1, host=True, health=0.9)],
                 copies=[dict(player_id=1, form=0xFF001111, ready=True)],
                 timings=dict(payload_bytes=500_000, transfer_ms=3999.9, retried=False, from_store=False, against_held=False))
    return host, guest


class SteamAdmission(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=AssertionError)
        self.ctx.wait_for.side_effect = observe
        self.ctx.actor_snapshot.return_value = dict(placement=dict(position=[3, 0, 5], has_3d=True, disabled=False))
        self.host, self.guest = steam_games()
        self.idle = dict(session=dict(state="idle"), join=dict(state="idle", visible=False), in_party=False)
        self.menu = dict(session=dict(active=False, world_ready=False), menus=["Main Menu"],
                         line=dict(online=False), player_id=0)

    def test_one_account_duo_is_rejected_before_saving_or_ending_local_play(self):
        ctx = self.ctx
        for user in (None, "shared"):
            ctx.instance_user.return_value = user
            with self.subTest(user=user), self.assertRaisesRegex(AssertionError, "COOP_CLIENT_USER"):
                join.scenario_guest_joins_by_invite(ctx)
        ctx.player_record.assert_not_called()
        ctx.console_on.assert_not_called()
        ctx.guest_leaves_to_main_menu.assert_not_called()
        ctx.player_command.assert_not_called()

    def test_observation_waits_for_a_matching_frame_and_rejects_an_old_reply(self):
        ctx = self.ctx
        game = ctx.game.return_value
        with patch.object(join_actions.time, "monotonic_ns", return_value=99):
            game.rpc.side_effect = [dict(ok=True, pending=True, request=99), dict(self.host, ok=True, request=99),
                                    dict(self.host, ok=True, request=98)]
            self.assertEqual(JoinActions.steam_status(ctx, "")["id"], 100)
            with self.assertRaisesRegex(AssertionError, "steam_status failed"):
                JoinActions.steam_status(ctx, "")
            self.assertEqual(game.rpc.call_args_list, [call(dict(cmd="steam_status", request=99))] * 3)

    def test_typed_invite_waits_for_its_own_confirmation_and_verified_owner(self):
        ctx = self.ctx
        ctx.steam_status.side_effect = [self.guest, dict(self.host, friend_name="A Friend"),
                                        dict(self.host, session=dict(self.host["session"], owner=999)),
                                        self.host, self.host]
        line = "Steam invite sent."
        ctx.session_ui.side_effect = [dict(system=[line]), dict(system=[line]), dict(system=[line, line])]
        self.assertEqual(JoinActions.invite_steam_friend(ctx, "", "client"), self.host)
        ctx.steam_command.assert_called_once_with("", "/invite A Friend")
        ctx.player_command.assert_not_called()

    def test_missing_or_ambiguous_friend_is_never_invited_by_an_unverified_name(self):
        ctx = self.ctx
        ctx.steam_status.side_effect = [self.guest, self.host]
        with self.assertRaisesRegex(AssertionError, "uniquely address"):
            JoinActions.invite_steam_friend(ctx, "", "client")
        ctx.steam_status.assert_called_with("", friend=300)
        ctx.steam_command.assert_not_called()
        ctx.client_steam_opens.assert_not_called()

    def test_invite_opens_the_hosts_link_and_selects_the_displayed_kept_key(self):
        ctx = self.ctx
        key = self.host["players"][0]["key"]
        row = dict(kind="kept", name="Rinara", level=1, key=key)
        choosing = dict(self.guest, join=dict(state="choosing_character", visible=True,
                                              characters=[dict(row, key="0000000000000002"), row]))
        ctx.steam_accounts.return_value = (100, 300)
        ctx.invite_steam_friend.return_value = self.host
        ctx.steam_status.side_effect = [dict(choosing, session=dict(choosing["session"], lobby=123)),
                                        choosing, choosing, self.guest]
        ctx.ui_element.return_value = dict(shown=True, text="Rinara, level 1")
        ctx.steam_arrival.return_value = dict(key=key)
        self.assertEqual(JoinActions.client_accepts_steam_invite(ctx, "kept", key)["key"], key)
        ctx.client_steam_opens.assert_called_once_with("steam://joinlobby/489830/830/100")
        ctx.ui_element.assert_called_once_with("client", "pick-1")
        ctx.tap_key.assert_called_once_with("client", 0x03)
        ctx.steam_arrival.assert_called_once_with(100, 300, 830)
        ctx.player_command.assert_not_called()

    def test_steam_creation_waits_for_the_race_list_and_loading_icon_before_input(self):
        ctx = self.ctx
        ctx.menus.side_effect = [{"Loading Menu"}, {RACE_MENU}, {RACE_MENU}, {RACE_MENU}]
        ctx.race_panel.side_effect = [-1, 0, 0, BODY_CATEGORY]
        ctx.menu_var.side_effect = [True, False]
        ctx.selects_race.side_effect = lambda race, read: self.assertEqual(ctx.menu_var.call_count, 2)
        ctx.player_snapshot.return_value = dict(identity=dict(name="Prisoner"))
        ctx.form_save.return_value = dict(data="aa")
        ctx.player_record.return_value = dict(tints=[dict(color=12)])
        made, sections, tints = JoinActions.makes_new_character(ctx)
        self.assertEqual(made["name"], NEW_CHARACTER_NAME)
        self.assertEqual(len(sections), 3)
        self.assertEqual(tints, [dict(color=12)])
        ctx.finishes_race_menu.assert_called_once_with("finishes and names the character", NEW_CHARACTER_NAME)

    def test_two_native_models_and_the_authenticated_guest_seat_are_required(self):
        ctx = self.ctx
        ctx.steam_status.side_effect = [self.host, self.guest]
        visit = JoinActions.steam_arrival(ctx, 100, 300, 830)
        self.assertEqual(visit["copy"], 0xFF000077)
        self.assertEqual(visit["key"], "0000000000000033")
        self.assertEqual(ctx.actor_snapshot.call_args_list, [call("", 0xFF000077), call("client", 0xFF001111)])
        for field, value in (("account", 301), ("key", "0000000000000000")):
            host, guest = steam_games()
            host["players"][0][field] = value
            ctx.steam_status.side_effect = [host, guest]
            with self.subTest(field=field), self.assertRaisesRegex(AssertionError, "wrong Steam character"):
                JoinActions.steam_arrival(ctx, 100, 300, 830)

    def test_lobby_alone_or_stale_party_cannot_complete_admission(self):
        ctx = self.ctx
        for change in (dict(world=29), dict(installed=False), dict(player_id=1), dict(in_party=False),
                       dict(join=dict(state="loading")), dict(session=dict(self.guest["session"], owner=300)),
                       dict(session=dict(self.guest["session"], lobby=829)), dict(copies=[]), dict(players=[]),
                       dict(copies=[dict(self.guest["copies"][0], player_id=4)]),
                       dict(players=[dict(self.guest["players"][0], health=-1)])):
            ctx.steam_status.side_effect = [self.host, dict(self.guest, **change)]
            with self.subTest(change=change):
                self.assertIsNone(JoinActions.steam_arrival(ctx, 100, 300, 830))
        ctx.steam_status.side_effect = [self.host, self.guest]
        ctx.actor_snapshot.return_value = {}
        self.assertIsNone(JoinActions.steam_arrival(ctx, 100, 300, 830))

    def test_whole_save_thresholds_exclude_retries_reuse_and_missing_observations(self):
        timing = self.guest["timings"]
        join._require_full_transfer(self.ctx, timing)
        for change in (dict(transfer_ms=4000), dict(transfer_ms=None), dict(transfer_ms=0), dict(payload_bytes=499_999),
                       dict(from_store=True), dict(retried=True), dict(against_held=True), dict(against_held=None)):
            with self.subTest(change=change), self.assertRaisesRegex(AssertionError, "whole Steam transfer"):
                join._require_full_transfer(self.ctx, dict(timing, **change))

    def test_leave_uses_chat_and_waits_for_the_guest_to_return(self):
        ctx = self.ctx
        ctx.steam_status.side_effect = [self.guest, dict(self.guest, join=dict(state="leaving", visible=True)),
                                        self.idle, self.idle]
        ctx.game.return_value.read_status.side_effect = [dict(self.menu, menus=["Loading Menu"]), self.menu]
        JoinActions.leave_steam(ctx, "client")
        ctx.steam_command.assert_called_once_with("client", "/leave")
        ctx.tap_key.assert_not_called()
        ctx.player_command.assert_not_called()
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)

    def test_leave_dismisses_a_refusal_then_backs_out_of_the_returned_picker(self):
        ctx = self.ctx
        refused = dict(session=self.guest["session"], in_party=False, join=dict(state="refused", visible=True))
        picker = dict(refused, join=dict(state="choosing_character", visible=True))
        ctx.steam_status.side_effect = [refused, refused, refused, picker, picker, self.idle]
        ctx.ui_element.side_effect = [dict(shown=False), dict(shown=True), dict(shown=True)]
        ctx.game.return_value.read_status.return_value = self.menu
        JoinActions.leave_steam(ctx, "client")
        self.assertEqual(ctx.ui_element.call_args_list, [call("client", "back"), call("client", "back"),
                                                        call("client", "back-out")])
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", ESCAPE_KEY)] * 2)
        ctx.steam_command.assert_not_called()

    def test_leave_waits_through_loading_and_dismisses_a_late_notice(self):
        ctx = self.ctx
        loading = dict(session=self.guest["session"], in_party=False, world=self.guest["world"],
                       join=dict(state="loading", visible=True))
        ended = dict(self.idle, join=dict(state="ended", visible=True))
        ctx.steam_status.side_effect = [loading, self.guest, self.guest, ended, ended,
                                        dict(self.idle, join=dict(state="ended", visible=False))]
        ctx.game.return_value.read_status.return_value = self.menu
        ctx.ui_element.return_value = dict(shown=True)
        JoinActions.leave_steam(ctx, "client")
        ctx.steam_command.assert_called_once_with("client", "/leave")
        ctx.ui_element.assert_called_once_with("client", "back")
        ctx.tap_key.assert_called_once_with("client", ESCAPE_KEY)

    def test_leave_waits_for_a_possible_picker_before_using_enter_for_chat(self):
        ctx = self.ctx
        connecting = dict(session=dict(state="connecting"), in_party=False, join=dict(state="connecting", visible=True))
        checking = dict(session=self.guest["session"], in_party=False, join=dict(state="checking", visible=True))
        pending = dict(checking, join=dict(state="receiving_world", visible=True))
        picker = dict(checking, join=dict(state="choosing_character", visible=True))
        ctx.ui_element.return_value = dict(shown=True)
        ctx.game.return_value.read_status.return_value = self.menu
        for progress in ([connecting, checking], [pending]):
            with self.subTest(stage=progress[0]["join"]["state"]):
                ctx.reset_mock()
                ctx.steam_status.side_effect = [*progress, picker, self.idle]
                JoinActions.leave_steam(ctx, "client")
                ctx.ui_element.assert_called_once_with("client", "back-out")
                ctx.tap_key.assert_called_once_with("client", ESCAPE_KEY)
                ctx.steam_command.assert_not_called()

    def test_admitted_transfer_can_only_be_cancelled_by_chat_with_input(self):
        ctx = self.ctx
        waiting = dict(session=self.guest["session"], in_party=False, world=self.guest["world"],
                       join=dict(state="receiving_world", visible=True))
        ctx.steam_status.side_effect = [waiting, waiting, waiting, self.idle]
        ctx.takes_input.side_effect = [False, True]
        ctx.game.return_value.read_status.return_value = self.menu
        JoinActions.leave_steam(ctx, "client")
        self.assertEqual(ctx.takes_input.call_count, 2)
        ctx.steam_command.assert_called_once_with("client", "/leave")
        ctx.tap_key.assert_not_called()

    def test_stuck_picker_times_out_without_repeating_escape(self):
        ctx = self.ctx
        ctx.steam_status.return_value = dict(session=self.guest["session"], in_party=False,
                                             join=dict(state="choosing_character", visible=True))
        ctx.ui_element.return_value = dict(shown=True)
        with self.assertRaisesRegex(AssertionError, "leaves Steam"):
            JoinActions.leave_steam(ctx, "client")
        ctx.tap_key.assert_called_once_with("client", ESCAPE_KEY)
        ctx.steam_command.assert_not_called()

    def test_departure_needs_the_same_host_without_the_guest_or_its_body(self):
        ctx = self.ctx
        empty = dict(self.host, players=[], copies=[])
        ctx.steam_status.side_effect = [self.host, dict(empty, session=dict(state="idle")), empty, empty]
        ready = dict(player_id=0, player=dict(has_3d=True), session=dict(world_ready=True))
        world = {"20": dict(role="own")}
        ctx.host.read_status.side_effect = [None, None, dict(ready, world={**world, str(0xFF000077): {}}),
                                            dict(ready, world=world)]
        join._steam_departure(ctx, dict(lobby=830, copy=0xFF000077))
        ctx.leave_steam.assert_called_once_with("client")
        self.assertEqual(ctx.steam_status.call_count, 4)
