"""Replay direct joins, Steam invitations, reloads and body traces without starting a game."""
import json
import tempfile
import unittest
from contextlib import ExitStack, nullcontext
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.join import JoinActions, _party_visit
from .actions.repro import ReproActions
from .checks import Missing, join as checks
from .common import ARMSMAN, BODY_CATEGORY, DOWN_KEY, FIREBOLT_SPELL, IRON_SWORD, NEW_CHARACTER_NAME, NORD_VAMPIRE_RACE, UP_KEY
from .errors import Inconclusive, TestFailure
from .scenarios import join
from .scenarios.recorded import guest_keeps_own_state_on_reload as reload
from .test_join_reload import status
from .test_join_world import KEPT, heartbeat
from .test_session_probes import steam_games


def poll(label, predicate, seconds, *, explain=None, **kwargs):
    for _ in range(3):
        if match := predicate():
            return match
    detail = explain() if explain else ""
    raise TestFailure(f"{label} after {seconds}s: {detail}")


def offline():
    ctx = Mock(failure=TestFailure, wait_for=poll, cleanup_errors=[])
    ctx.samples = []

    def observe(event, **data):
        if event == "sample":
            ctx.samples.append(json.loads(json.dumps(data, allow_nan=False)))

    ctx.observe = observe
    return ctx


class LocalVisits(unittest.TestCase):
    def test_old_world_and_two_different_installations_never_complete_one_load(self):
        ctx = offline()
        ctx.host.rpc.side_effect = [status(41, 1), status(42, 1), status(43, 1)]
        ctx.guest.rpc.side_effect = [status(41), status(41), status(42)]
        with self.assertRaisesRegex(TestFailure, "world was 42, expected 43") as failure:
            _party_visit(ctx, (41, 7))
        self.assertNotIsInstance(failure.exception, Inconclusive)
        last = ctx.samples[-1]
        self.assertEqual(last["differences"], checks.world_problems(last["row"]))
        self.assertEqual(last["polls"], 3)
        self.assertEqual(ctx.guest.rpc.call_count, 3)

    def test_disconnect_is_fatal_even_when_the_other_game_cannot_answer(self):
        ctx = offline()
        ctx.host.rpc.return_value = None
        ctx.guest.rpc.side_effect = [dict(session=dict(state="disconnected")), status(42)]
        with self.assertRaisesRegex(TestFailure, "disconnected"):
            _party_visit(ctx, (41, 7))
        self.assertEqual(ctx.guest.rpc.call_count, 1)
        self.assertIn("disconnected", ctx.samples[0]["differences"][0])

    def test_background_transfer_explains_both_counters_without_reading_after_timeout(self):
        ctx = offline()
        ctx.host.rpc.return_value = status(seat=1)
        ctx.guest.rpc.return_value = status()
        ctx.player_command.side_effect = [status(), status(ahead=4), status(ahead_bytes=201), status()]
        with self.assertRaisesRegex(TestFailure, "ahead .*ahead_bytes"):
            with JoinActions.guest_receives_save(ctx):
                pass
        self.assertEqual(ctx.player_command.call_count, 4)
        self.assertEqual(ctx.samples[-1]["differences"], checks.ahead_problems(ctx.samples[-1]["row"]))

    def test_direct_refusal_keeps_the_current_request_and_does_not_retry(self):
        ctx = offline()
        ctx.session_port.return_value = 2468
        ctx.player_command.return_value = dict(request="current")
        ctx.finishes_join.side_effect = lambda *a, **kw: JoinActions.finishes_join(ctx, *a, **kw)
        refused = heartbeat("refused", state="failed")
        refused["game"]["join"].update(reason="mods_differ", details=["extra X"])
        ctx.guest.read_status.side_effect = [heartbeat(request="old"), refused, heartbeat()]
        with self.assertRaisesRegex(TestFailure, "mods_differ.*extra X"):
            JoinActions.joins_with_world(ctx, "local admission")
        ctx.player_command.assert_called_once_with("client", {"cmd": "join_world", "port": 2468})
        self.assertEqual(ctx.guest.read_status.call_count, 2)
        self.assertEqual(ctx.samples[0]["row"]["session"]["request"], "current")

    def test_restore_reports_both_players_identity_equipment_and_position(self):
        saved = dict(name="Rin", key="one", level=9, magic={"left": "Heal"})
        row = dict(saved=saved, now=saved, position=[0, 0, 0], at=[100, 0, 0])
        self.assertEqual(checks.restored_problems(dict(host=row, guest=row)), [])
        bad = dict(row, now=dict(saved, key="two", magic={}), at=[100.01, 0, 0])
        self.assertEqual(len(checks.restored_problems(dict(host=bad, guest=bad))), 6)

    def test_rested_position_and_frame_are_one_live_reading_even_across_a_move(self):
        ctx = offline()
        game = ctx.game.return_value
        game.read_status.side_effect = [dict(frames=dict(frames=f), player=dict(position=[x, 0, 0]))
                                        for f, x in ((100, 0), (105, 1), (110, 1.5))]
        self.assertEqual(JoinActions.player_rests(ctx, "client"), [1.5, 0, 0])
        self.assertEqual(game.read_status.call_args_list, [call(live=True)] * 3)
        self.assertEqual(ctx.samples[-1]["row"]["resting_since"], 105)
        ctx.game_frame.assert_not_called()
        ctx.my_position.assert_not_called()

    def test_reset_needs_both_clocks_the_level_and_over_180_new_frames_on_each_side(self):
        ctx = offline()
        ready = dict(online=True, time=dict(hour=12.25))
        ctx.game_state.side_effect = [ready, ready, dict(ready, online=False), ready, ready, ready]
        ctx.player_record.side_effect = [dict(level=n) for n in (10, 9, 9, 9)]
        ctx.both_see_each_other.return_value = {"host": {21: [1, 0, 0]}, "client": {22: [0, 0, 0]}}
        ctx.game_frame.side_effect = [10, 20, 191, 200, 192, 201]
        JoinActions.party_restored(ctx, 9)
        self.assertEqual(ctx.game_state.call_count, 6)
        self.assertEqual(ctx.game_frame.call_count, 6)
        ctx.remove_host_npc.assert_called_once_with(ctx.spawn_beside_host.return_value)
        ctx.game_state.side_effect = [ready] * 6
        ctx.player_record.side_effect = [dict(level=10)] * 3
        with self.assertRaisesRegex(TestFailure, "level was 10"):
            JoinActions.party_restored(ctx, 9)
        ctx.spawn_beside_host.assert_called_once()

    def familiar(self):
        ctx = offline()
        ctx.has_spell.return_value = False
        ctx.player_copy.return_value = 41
        actors = {"familiar": {"host": 81, "guest": 92}, "guest_player": {"host": 41, "guest": 20}}
        ctx.resolve.side_effect = lambda name, who: actors[name][who]
        ctx.expect_commanded.side_effect = lambda *args: ReproActions.expect_commanded(ctx, *args)
        ctx.player_command.side_effect = lambda game, command: dict(commander={81: 41, 92: 20}[command["actor"]])
        ctx.actor_snapshot.return_value = dict(visuals=[0x3B6CB])
        ctx.player_record.return_value = dict(key="guest", items={})
        ctx.kept_records.return_value = {"guest": {"items": {"0:A": 1}}}
        ctx.effect_spells.return_value = [0x640B6]
        return ctx

    def test_one_shared_familiar_before_saving_and_the_first_complete_caster_reading_after_load(self):
        for spell, caster in ((0, 0), (0x640B6, 0x640B6)):
            with self.subTest(spell=spell):
                ctx = self.familiar()
                ctx.player_snapshot.side_effect = [{}, dict(state=dict(casting=[0, 0, 0, caster]), effects=[dict(spell=spell)])]
                if caster:
                    with self.assertRaisesRegex(TestFailure, "instant caster.*summon effect"):
                        join.scenario_host_loads_active_summon(ctx)
                else:
                    join.scenario_host_loads_active_summon(ctx)
                before = ctx.method_calls[:ctx.method_calls.index(call.host_loads_party(False))]
                self.assertIn(call.name_players(), before)
                self.assertIn(call.find("Familiar", "familiar"), before)
                self.assertIn(call.expect("familiar", "agree"), before)
                self.assertIn(call.player_command("", {"cmd": "commanded", "actor": 81}), before)
                self.assertIn(call.player_command("client", {"cmd": "commanded", "actor": 92}), before)
                self.assertIn(call.expect("familiar", "guest_npcs", seconds=5), before)
                self.assertEqual(before[-1], call.effect_spells("client"))
                ctx.cast_spell.assert_called_once_with("client", None, 0x640B6)
                ctx.host_loads_party.assert_called_once_with(False)
                ctx.unstage.assert_called_once()
                self.assertEqual(ctx.player_snapshot.call_count, 2)

    def test_a_missing_shader_fails_but_an_unreadable_one_is_inconclusive(self):
        for visuals, verdict in (([], TestFailure), (None, Inconclusive)):
            ctx = self.familiar()
            ctx.actor_snapshot.side_effect = [dict(visuals=[0x3B6CB]), dict(visuals=visuals)]
            with self.subTest(visuals=visuals), self.assertRaisesRegex(verdict, "guest.*shader") as error:
                join.scenario_host_loads_active_summon(ctx)
            self.assertIs(type(error.exception), verdict)
            ctx.host_loads_party.assert_not_called()
            ctx.unstage.assert_called_once()

    def test_a_familiar_commanded_by_the_host_never_reaches_the_save(self):
        ctx = self.familiar()
        ctx.player_command.side_effect = lambda game, command: dict(commander=20)
        with self.assertRaisesRegex(TestFailure, "host.*commander 20, expected 41") as failure:
            join.scenario_host_loads_active_summon(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        ctx.cast_spell.assert_called_once()
        ctx.host_loads_party.assert_not_called()

    def test_expiry_during_the_pre_save_checks_cannot_prove_the_load_cleared_the_summon(self):
        ctx = self.familiar()
        ctx.effect_spells.side_effect = [[0x640B6], []]
        with self.assertRaisesRegex(Inconclusive, "still summoning at save"):
            join.scenario_host_loads_active_summon(ctx)
        ctx.host_loads_party.assert_not_called()
        self.assertEqual(ctx.console_on.call_args_list[-4:], [
            call("client", "player.removeitem a 1"), call("client", "player.dispel 640B6"),
            call("", "29.dispel 640B6"), call("client", "player.removespell 640B6")])
        ctx.unstage.assert_called_once()

    def test_elsewhere_resolves_the_dead_copy_again_and_repeats_only_the_read_on_a_gap(self):
        ctx = offline()
        ctx.spawn_host_npc.return_value = (40, 101, 20)
        ctx.player_cell.side_effect = [12, 33]
        ctx.takes_input.return_value = True
        ctx.check_desync.side_effect = [Inconclusive("loading"), []]
        ctx.game_state.return_value = dict(online=True)
        ctx.actor_place.return_value = {"has_3d": True}
        ctx.guest.read_status.side_effect = [dict(actors={form: {"session_id": 101}}, world={form: {"state": {"dead": True}}})
                                             for form in ("20", "44")]
        join.scenario_guest_joins_elsewhere(ctx)
        self.assertEqual(ctx.actor_place.call_args_list, [call("client", 20), call("client", 44)])
        ctx.rejoin_client.assert_called_once()
        ctx.remove_host_npc.assert_called_once_with(40)
        self.assertEqual(ctx.check_desync.call_count, 2)


class PartySaves(unittest.TestCase):
    def test_only_a_correctly_named_f5_pair_can_populate_the_second_playthrough(self):
        loaded = dict(character="0BADF00D", modded=True, game_modded=True)
        ids = [loaded["character"], "0C0FFEE0"]
        for stem, correct in (("Quicksave0_0BADF00D_1_Test", True), ("Quicksave0_0BADF00D_0_Test", False),
                              ("Quicksave0_0C0FFEE0_1_Test", False)):
            with self.subTest(stem=stem), tempfile.TemporaryDirectory() as folder:
                ctx = offline()
                quick, other = Path(folder, stem + ".ess"), Path(folder, "Save900.ess")
                quick.write_bytes(b"TESV_SAVEGAME")
                quick.with_suffix(".skse").write_bytes(b"SKSE")
                ctx.make_host_quicksave.return_value = quick
                ctx.saves_written.side_effect = lambda path: path.exists
                ctx.scan_saves.return_value = dict(characters=ids)
                ctx.journal_character_rows.return_value = dict(saves=1, rows=ids + ["FFFFFFFF"])
                with (ExitStack() as files, patch.object(join, "host_playthrough", return_value=nullcontext((loaded, files))),
                      patch.object(join.native_save, "save_path", return_value=other)):
                    if correct:
                        join.scenario_host_quicksaves_after_loading_unflagged_save(ctx)
                        self.assertEqual(other.read_bytes(), quick.read_bytes())
                        self.assertEqual(other.with_suffix(".skse").read_bytes(), b"SKSE")
                        ctx.journal_character_rows.assert_called_once_with("")
                    else:
                        with self.assertRaisesRegex(TestFailure, stem):
                            join.scenario_host_quicksaves_after_loading_unflagged_save(ctx)
                        self.assertFalse(other.exists())
                        ctx.scan_saves.assert_not_called()
                ctx.make_host_quicksave.assert_called_once()
                self.assertFalse(list(Path(folder).iterdir()))

    def test_unmodded_game_stops_before_f5_and_a_missing_list_reading_is_not_an_empty_list(self):
        ctx = offline()
        visit = nullcontext((dict(game_modded=False), None))
        with patch.object(join, "host_playthrough", return_value=visit), self.assertRaisesRegex(Inconclusive, "modded"):
            join.scenario_host_quicksaves_after_loading_unflagged_save(ctx)
        ctx.make_host_quicksave.assert_not_called()
        with self.assertRaisesRegex(Missing, "saves"):
            checks.catalogue_problems(dict(rows=["FFFFFFFF"]), ["FFFFFFFF"])
        self.assertTrue(checks.catalogue_problems(dict(saves=None, rows=["FFFFFFFF"]), ["FFFFFFFF"]))

    def test_quickload_preserves_distinct_settings_then_the_guest_uses_the_key_and_rejoins(self):
        ctx = offline()
        guest = dict(reload.GUEST, **reload.VIEW, damage=[-40.0, 0, 0])
        ctx.player_record.return_value = dict(key="guest", items={reload.SWORD: 2})
        ctx.kept_records.return_value = {"guest": dict(items={reload.SWORD: 2}, own=guest)}
        ctx.player_command.side_effect = [guest, guest, reload.HOST, dict(guest, damage=[-20.0, 0, 0]), reload.HOST,
                                           dict(actor=dict(state=dict(hands=[0, 0x13790]))),
                                           dict(actor=dict(state=dict(hands=reload.HANDS))), guest, guest]
        ctx.takes_input.return_value = True
        with patch.object(reload, "stage_favorites"), patch.object(reload, "WINDOWS", False):
            reload.run(ctx)
        ctx.host_loads_party.assert_called_once_with(quick=True)
        ctx.hold_key.assert_any_call("client", "1", 0.1)
        hands = call.expect("guest_player", "actor", game="guest", value=reload.HANDS, field="state.hands", seconds=5)
        self.assertEqual([c for c in ctx.method_calls if c[0] in ("expect", "disconnect_client", "joins_with_world")],
                         [hands, call.disconnect_client(), call.joins_with_world(what="with its own favorites and effects"), hands])
        ctx.unstage.assert_called_once()
        self.assertFalse(ctx.cleanup_errors)

    def test_a_missing_setting_cannot_hide_a_wrong_key_or_lost_health_damage(self):
        expected = dict(reload.GUEST, **reload.VIEW, damage=[-40.0, 0, 0])
        row = dict(expected, first_person=None)
        with self.assertRaisesRegex(Missing, "first_person"):
            checks.saved_settings(row, expected)
        row.update(spell_hotkeys=reload.HOST["spell_hotkeys"], damage=[0, 0, 0])
        self.assertRegex(" ".join(checks.saved_settings(row, expected)), "spell_hotkeys.*damage.*first_person")

    def test_a_favorite_without_its_sword_stack_is_not_a_saveable_record(self):
        ctx = offline()
        ctx.player_record.return_value = dict(key="guest", items={reload.SWORD: 2})
        sword = dict(items={reload.SWORD: 2}, own=dict(favorite_items=[]))
        favorite = dict(items={}, own=reload.GUEST)
        ctx.kept_records.side_effect = [{"guest": row} for row in (sword, favorite, favorite)]
        with self.assertRaisesRegex(TestFailure, "swords was 0, expected 2") as failure:
            reload.kept_favorite(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)


class SteamVisits(unittest.TestCase):
    def setUp(self):
        self.ctx = offline()
        self.host, self.guest = steam_games()
        self.ctx.actor_snapshot.return_value = dict(placement=dict(has_3d=True, disabled=False, position=[1, 2, 3]))
        games = patch.object(join, "_steam_games", return_value=nullcontext(None))
        games.start()
        self.addCleanup(games.stop)

    def arrival(self):
        self.ctx.steam_status.side_effect = [self.host, self.guest]
        return JoinActions.steam_arrival(self.ctx, 100, 300, 830)

    def test_party_panel_uses_character_names_from_the_opposite_roster_not_steam_personas(self):
        ctx = self.ctx
        visit = self.arrival()
        self.assertEqual((visit["host_name"], visit["guest_name"]), ("Prisoner", "Rinara"))
        self.assertEqual(checks.steam_problems(ctx.samples[0]["row"]), [])
        ctx.client_accepts_steam_invite.return_value = visit
        ctx.session_ui.side_effect = [dict(party=["Rinara"]), dict(party=["Prisoner"])]
        with patch.object(join, "_steam_departure") as leave:
            join.scenario_guest_joins_by_invite(ctx)
            leave.assert_called_once_with(ctx, visit)
            ctx.session_ui.side_effect = [dict(party=["Rinara"])] + [dict(party=[self.host["name"]])] * 3
            with self.assertRaisesRegex(TestFailure, "Prisoner"):
                join.scenario_guest_joins_by_invite(ctx)
            self.assertEqual(leave.call_count, 1)

    def test_blank_or_missing_host_name_is_never_replaced_by_an_empty_label(self):
        self.guest["players"][0]["name"] = ""
        self.assertIsNone(self.arrival())
        del self.guest["players"][0]["name"]
        with self.assertRaisesRegex(Inconclusive, "name"):
            self.arrival()

    def test_transient_party_gap_never_reissues_invite_or_selection(self):
        ctx = self.ctx
        ctx.steam_accounts.return_value = (100, 300)
        ctx.invite_steam_friend.return_value = self.host
        picked = dict(name="Rinara", key=self.host["players"][0]["key"], kind="bring")
        panel = dict(state="choosing_character", visible=True, characters=[picked])
        offer = dict(self.guest, join=panel)
        missing = dict(self.guest, players=[dict(host=True, player_id=1, health=1.0)])
        ctx.steam_status.side_effect = [offer, offer, self.guest, self.host, missing, self.host, self.guest]
        ctx.ui_element.return_value = dict(shown=True, text="1. Rinara")
        ctx.steam_arrival.side_effect = lambda *args: JoinActions.steam_arrival(ctx, *args)
        visit = JoinActions.client_accepts_steam_invite(ctx)
        self.assertEqual(visit["host_name"], "Prisoner")
        ctx.client_steam_opens.assert_called_once()
        ctx.invite_steam_friend.assert_called_once()
        ctx.tap_key.assert_called_once_with("client", 2)
        self.assertEqual(ctx.steam_arrival.call_count, 2)
        self.assertFalse(ctx.cleanup_errors)

    def test_cold_transfer_needs_the_clock_and_reports_every_violation(self):
        ctx = self.ctx
        ctx.client_accepts_steam_invite.return_value = self.arrival()
        join.scenario_steam_join_sends_save_fast(ctx)
        self.guest["timings"].update(transfer_ms=4000, payload_bytes=499999, retried=True)
        with self.assertRaisesRegex(TestFailure, "retried.*500000.*4000"):
            join.scenario_steam_join_sends_save_fast(ctx)
        del self.guest["timings"]["transfer_ms"]
        with self.assertRaisesRegex(Inconclusive, "transfer_ms"):
            join.scenario_steam_join_sends_save_fast(ctx)

    def test_hosting_alone_then_switching_lobbies_requires_a_new_announcement(self):
        ctx = self.ctx
        ctx.invite_steam_friend.return_value = dict(players=[], player_id=1, session=dict(lobby=110))
        ctx.client_accepts_steam_invite.return_value = self.arrival()
        ctx.player_record.return_value = dict(name="Rinara")
        notice = "Rinara joined the party."
        with patch.object(join.solo_save, "console_save"), patch.object(join, "_solo_from_menu"), \
                patch.object(join, "_steam_departure") as leave:
            ctx.session_ui.side_effect = [dict(system=[]), dict(system=[notice])]
            join.scenario_loaded_save_hosts_then_joins_friend(ctx)
            ctx.session_ui.side_effect = [dict(system=[notice])] * 4
            with self.assertRaisesRegex(TestFailure, "new host announces"):
                join.scenario_loaded_save_hosts_then_joins_friend(ctx)
            self.assertEqual(leave.call_count, 1)

    def test_second_invite_cannot_restore_a_character_with_a_different_name(self):
        ctx = self.ctx
        visit = dict(self.arrival(), appearance="chosen")
        ctx.client_accepts_steam_invite.return_value = visit
        with patch.object(join.solo_save, "console_save"), patch.object(join, "_check_created"), \
                patch.object(join, "_steam_departure"):
            ctx.player_snapshot.return_value = dict(identity=dict(name=NEW_CHARACTER_NAME))
            join.scenario_first_time_join_by_invite(ctx)
            self.assertEqual(ctx.client_accepts_steam_invite.call_args_list, [call("new"), call("kept", key=visit["key"])])
            ctx.player_snapshot.return_value = dict(identity=dict(name="Prisoner"))
            with self.assertRaisesRegex(TestFailure, "Prisoner"):
                join.scenario_first_time_join_by_invite(ctx)


class CreatedCharacter(unittest.TestCase):
    def test_created_character_checks_both_identities_sections_kit_and_faces(self):
        ctx = offline()
        face = dict(name=NEW_CHARACTER_NAME, female=True, weight=51.0, race=0x13745)
        tint = dict(name="paint", color=4, alpha=.6)
        record = dict(tints=[tint], items={"0:3C9FE": 1, "0:3CA00": 1, "0:F": 12}, key=KEPT["key"])
        ctx.player_record.return_value = record
        ctx.joins_creating.return_value = (face, {16: "0102"}, [tint])
        ctx.client_on_host.return_value = 41
        ctx.player_snapshot.return_value = ctx.actor_snapshot.return_value = dict(identity=face)
        ctx.form_save.return_value = dict(flags=16, data="0102")
        ctx.has_spell.return_value = True
        ctx.item_count.return_value = 1
        ctx.player_command.return_value = dict(tints=[dict(tint, alpha=.60001)], painted=True)
        ctx.kept_records.return_value = {KEPT["key"]: face}
        with patch.object(join.solo_save, "console_save"):
            join.scenario_guest_makes_character_then_joins(ctx)
            self.assertEqual(ctx.has_spell.call_count, 8)
            self.assertEqual(ctx.form_save.call_count, 3)
            row = ctx.samples[0]["row"]
            self.assertEqual(checks.appearance_problems(row), [])
            ctx.actor_snapshot.return_value = dict(identity=dict(face, name="Host", race=1))
            ctx.player_record.return_value = dict(record, tints=[], items={})
            with self.assertRaisesRegex(TestFailure, "host copy name.*host copy race.*tints.*kit"):
                join.scenario_guest_makes_character_then_joins(ctx)
            self.assertEqual(ctx.restart_client.call_count, 2)

    def test_bring_requires_a_fresh_key_and_the_sword_at_the_spacing_limit(self):
        ctx = offline()
        old = KEPT["key"]
        new = "0000000000000003"
        own = dict(name="Ana", level=9, perks=[ARMSMAN], spells=[FIREBOLT_SPELL])
        ctx.guest.read_status.return_value = dict(player_id=0, menus=["HUD Menu"], player=dict(has_3d=True),
                                                  line=dict(online=False), session=dict(world_ready=True, active=False))
        ctx.game_state.return_value = dict(online=True)
        ctx.kept_records.side_effect = [{old: {}}, {new: own}, {old: {}}]
        ctx.my_position.side_effect = [[0, 0, 0], [250, 0, 0]]
        ctx.player_record.side_effect = [own, dict(own, key=new, items={f"0:{IRON_SWORD:X}": 1}),
                                         own, dict(own, key=old, items={})]
        join.scenario_guest_brings_character_into_hosts_world(ctx)
        with self.assertRaisesRegex(TestFailure, "reused.*sword"):
            join.scenario_guest_brings_character_into_hosts_world(ctx)
        self.assertEqual(ctx.joins_picking.call_count, 2)

    def test_each_race_change_opens_body_and_stays_there(self):
        ctx = offline()
        ctx.race_panel.side_effect = [0, 0, 1, 2, BODY_CATEGORY, BODY_CATEGORY, BODY_CATEGORY, 0,
                                       2, 1, BODY_CATEGORY, BODY_CATEGORY]
        ctx.player_snapshot.side_effect = [dict(identity=dict(race=i)) for i in (1, 2, 2, 1)]
        join.scenario_race_menu_tab_after_race_change(ctx)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", UP_KEY), call("client", DOWN_KEY)])
        self.assertEqual(ctx.clicks_race_tab.call_args_list, [call(), call(back=True), call()])
        ctx.race_panel.side_effect = [0, 0, 1, 2, BODY_CATEGORY, BODY_CATEGORY + 1]
        ctx.player_snapshot.side_effect = [dict(identity=dict(race=i)) for i in (1, 2)]
        with self.assertRaisesRegex(TestFailure, "one click"):
            join.scenario_race_menu_tab_after_race_change(ctx)

    def test_restyled_vampire_requires_the_original_base_sections_and_painted_face(self):
        ctx = offline()
        ctx.player_copy.return_value = 41
        ctx.race_panel.return_value = 0
        ctx.menus.return_value = {"HUD Menu"}
        ctx.takes_input.return_value = True
        ctx.other_players.return_value = {41: [1, 2, 3]}
        ctx.player_snapshot.return_value = dict(identity=dict(name="Restyled"))
        ctx.player_race_on_host.return_value = NORD_VAMPIRE_RACE
        ctx.form_save.return_value = dict(flags=16, data="0102")
        face = dict(tints=[dict(name="paint", color=12, alpha=.5)], painted=True)
        ctx.player_command.return_value = face
        join.scenario_guest_changes_looks_in_session(ctx)
        ctx.styles_character.assert_called_once()
        ctx.finishes_race_menu.assert_called_once()
        self.assertEqual(ctx.form_save.call_count, 6)
        self.assertEqual(ctx.player_command.call_count, 4)
        ctx.player_command.side_effect = [face, face] + [face, dict(tints=[], painted=False)] * 3
        with self.assertRaisesRegex(TestFailure, "vampire change.*painted.*tints"):
            join.scenario_guest_changes_looks_in_session(ctx)
        self.assertEqual(ctx.rejoin_client.call_count, 2)

    def test_a_replacement_during_the_face_change_is_fatal_even_if_the_original_returns(self):
        ctx = offline()
        ctx.player_copy.return_value = 41
        ctx.race_panel.return_value = 0
        ctx.menus.return_value = {"HUD Menu"}
        ctx.takes_input.return_value = True
        ctx.other_players.side_effect = [{42: [1, 2, 3]}, {41: [1, 2, 3]}]
        with self.assertRaisesRegex(TestFailure, "replaced"):
            join.scenario_guest_changes_looks_in_session(ctx)
        self.assertEqual(ctx.other_players.call_count, 1)
        ctx.rejoin_client.assert_called_once()


class HostMotion(unittest.TestCase):
    def test_failed_join_still_stops_and_archives_the_trace(self):
        ctx = offline()
        ctx.player_snapshot.return_value = dict(placement=dict(position=[0, 0, 0]))
        ctx.log_trail.return_value = ([], 1)
        ctx.joins_with_world.side_effect = TestFailure("admission refused")
        frame = dict(id=20, position=[0, 0, 0], t=1)
        ctx.host.rpc.side_effect = [dict(ok=True), dict(ok=True, dropped=0, entries=[frame])]
        with tempfile.TemporaryDirectory() as folder, patch.object(join, "TRACES", Path(folder)):
            with self.assertRaisesRegex(TestFailure, "admission refused"):
                join.scenario_guest_arrival_leaves_host_in_place(ctx)
            self.assertEqual(json.loads(next(Path(folder).glob("*/bodies.json")).read_text()), [frame])
        self.assertEqual(ctx.host.rpc.call_args.args[0], {"cmd": "body_trace", "stop": True})
        self.assertFalse(ctx.cleanup_errors)

    def run_trace(self, end, dropped=0, during=None):
        ctx = offline()
        ctx.player_snapshot.side_effect = [dict(placement=dict(position=p)) for p in ([0, 0, 0], end)]
        ctx.log_trail.side_effect = [([], 7), ([dict(time_ms=102100, text="copy appeared")], 8)]
        ctx.player_copy.return_value = 22

        def frame(stamp, pos, actor=20):
            return dict(t=int(stamp * 1e6), id=actor, position=pos)

        ctx.host.rpc.side_effect = [dict(ok=True, entries=[]),
            dict(ok=not dropped, dropped=dropped, entries=[frame(99, [0, 0, 0])]),
            dict(ok=True, dropped=0, entries=[frame(102.1, during or end), frame(102.2, end, 22)]),
            dict(ok=True, dropped=0, entries=[frame(102.3, end)])]
        with tempfile.TemporaryDirectory() as folder, patch.object(join, "TRACES", Path(folder)), \
                patch.object(join.time, "time", return_value=100):
            try:
                join.scenario_guest_arrival_leaves_host_in_place(ctx)
            finally:
                self.assertTrue(ctx.host.rpc.call_args.args[0]["stop"])
                frames = json.loads(next(Path(folder).glob("*/bodies.json")).read_text())
                self.assertEqual([f["id"] for f in frames], [20, 20, 22, 20])
                ctx.joins_with_world.assert_called_once_with("arrives")
                self.assertFalse(ctx.cleanup_errors)

    def test_trace_includes_the_batch_drained_when_the_copy_is_added(self):
        self.run_trace([10, 0, 20])
        # A push followed by a snap back is invisible in an endpoint comparison.
        with self.assertRaisesRegex(TestFailure, "moved 25.*102.1"):
            self.run_trace([0, 0, 0], during=[0, 25, 0])
        with self.assertRaisesRegex(Inconclusive, "body trace lost"):
            self.run_trace([0, 0, 0], dropped=1)
        with self.assertRaisesRegex(TestFailure, "moved.*copy appeared"):
            self.run_trace([11, 0, 0], dropped=1)
