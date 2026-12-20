"""Replay direct joins, Steam invitations, reloads and body traces without starting a game."""
import json
import tempfile
import unittest
from contextlib import nullcontext
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.join import JoinActions
from .actions.session import party_visit
from .actions.repro import ReproActions
from .checks import Missing, join as checks
from .common import ARMSMAN, FIREBOLT_SPELL, NEW_CHARACTER_NAME, NORD_VAMPIRE_RACE
from .errors import Inconclusive, TestFailure
from .actions import arrival_trace, looks as looks_actions, personal_state as reload
from .actions.create_guest import CreatedCharacter
from .actions.steam_visits import SteamFriends
from .scenarios.combat import guest_summons_familiar
from .scenarios.session import (
    first_time_join_by_invite, guest_brings_character_into_hosts_world, guest_changes_looks_in_session,
    guest_joins_by_invite, guest_joins_elsewhere, guest_keeps_own_state_on_reload, loaded_save_hosts_then_joins_friend,
)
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
            party_visit(ctx, (41, 7))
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
            party_visit(ctx, (41, 7))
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

    def test_a_guest_still_loading_is_not_back_yet(self):
        ready = dict(online=True, time=dict(hour=12.25))

        def restored(*levels):
            ctx = offline()
            ctx.game_state.return_value = ready
            ctx.player_record.side_effect = levels
            ctx.both_see_each_other.return_value = {"host": {21: [1, 0, 0]}, "client": {22: [0, 0, 0]}}
            ctx.game_frame.side_effect = [10, 20, 191, 201]
            JoinActions.party_restored(ctx, 9)

        refused = "[client] {'cmd': 'player_record'} refused: "
        loading = TestFailure(refused + "world loading")
        restored(loading, dict(level=9), dict(level=9))
        with self.assertRaisesRegex(TestFailure, "level was 10"):
            restored(loading, dict(level=10), dict(level=10))
        with self.assertRaisesRegex(Inconclusive, "loading its world"):
            restored(loading, loading, loading)
        with self.assertRaisesRegex(TestFailure, "player unavailable"):
            restored(TestFailure(refused + "player unavailable"), dict(level=9), dict(level=9))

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
                        guest_summons_familiar.run(ctx)
                else:
                    guest_summons_familiar.run(ctx)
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
                guest_summons_familiar.run(ctx)
            self.assertIs(type(error.exception), verdict)
            ctx.host_loads_party.assert_not_called()
            ctx.unstage.assert_called_once()

    def test_a_familiar_commanded_by_the_host_never_reaches_the_save(self):
        ctx = self.familiar()
        ctx.player_command.side_effect = lambda game, command: dict(commander=20)
        with self.assertRaisesRegex(TestFailure, "host.*commander 20, expected 41") as failure:
            guest_summons_familiar.run(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        ctx.cast_spell.assert_called_once()
        ctx.host_loads_party.assert_not_called()

    def test_expiry_during_the_pre_save_checks_cannot_prove_the_load_cleared_the_summon(self):
        ctx = self.familiar()
        ctx.effect_spells.side_effect = [[0x640B6], []]
        with self.assertRaisesRegex(Inconclusive, "still summoning at save"):
            guest_summons_familiar.run(ctx)
        ctx.host_loads_party.assert_not_called()
        self.assertEqual(ctx.console_on.call_args_list[-4:], [
            call("client", "player.removeitem a 1"), call("client", "player.dispel 640B6"),
            call("", "29.dispel 640B6"), call("client", "player.removespell 640B6")])
        ctx.unstage.assert_called_once()

    def elsewhere(self):
        ctx = offline()
        ctx.player_cell.side_effect = [12, 33]
        ctx.takes_input.return_value = True
        ctx.check_desync.return_value = []
        ctx.game_state.return_value = dict(online=True)
        return ctx

    def test_a_returning_guest_lands_on_the_unpushed_host_and_repeats_only_the_read_on_a_gap(self):
        ctx = self.elsewhere()
        ctx.check_desync.side_effect = [Inconclusive("loading"), []]
        with patch.object(guest_joins_elsewhere, "watched_host") as watch:
            guest_joins_elsewhere.run(ctx)
        host = watch.return_value.__enter__.return_value
        self.assertEqual(host.method_calls, [call.expect_not_pushed(), call.expect_guest_on_spot()])
        self.assertEqual([c[0] for c in ctx.method_calls if c[0] in ("disconnect_client", "console_on", "rejoin_client")],
                         ["disconnect_client", "console_on", "rejoin_client"])
        self.assertEqual(ctx.players_together.call_count, 2)
        self.assertEqual(ctx.check_desync.call_count, 2)

    def test_a_guest_stranded_elsewhere_rejoins_for_the_next_scenario(self):
        ctx = self.elsewhere()
        ctx.rejoin_client.side_effect = [TestFailure("refused"), None]
        ctx.game_state.return_value = dict(online=False)
        with patch.object(guest_joins_elsewhere, "watched_host"), self.assertRaisesRegex(TestFailure, "refused"):
            # The patched watch must not swallow the failure.
            guest_joins_elsewhere.watched_host.return_value.__exit__.return_value = False
            guest_joins_elsewhere.run(ctx)
        self.assertEqual(ctx.rejoin_client.call_count, 2)
        ctx.players_together.assert_called_once()

    def test_the_shared_spot_is_the_hosts_own_not_a_place_beside_it(self):
        self.assertEqual(checks.shared_spot(dict(host=[0, 0, 0], guest=[6, 8, 30])), [])
        self.assertRegex(checks.shared_spot(dict(host=[0, 0, 0], guest=[100, 0, 0]))[0], "100.0 units")
        with self.assertRaises(Missing):
            checks.shared_spot(dict(host=[0, 0, 0], guest=None))


class PartySaves(unittest.TestCase):
    def test_quickload_preserves_distinct_settings_then_the_guest_uses_the_key_and_rejoins(self):
        ctx = offline()
        guest = dict(reload.GUEST, **reload.VIEW, damage=[-40.0, 0, 0])
        ctx.player_record.return_value = dict(key="guest", items={reload.SWORD: 2})
        ctx.kept_records.return_value = {"guest": dict(items={reload.SWORD: 2}, own=guest)}
        held = dict(actor=dict(state=dict(hands=reload.HANDS)))
        ctx.player_command.side_effect = [guest, guest, reload.HOST, dict(guest, damage=[-20.0, 0, 0]), reload.HOST,
                                           dict(actor=dict(state=dict(hands=[0, 0x13790]))), held, guest, held, guest]
        ctx.takes_input.return_value = True
        with patch.object(reload, "stage_favorites"), patch.object(reload, "WINDOWS", False):
            guest_keeps_own_state_on_reload.run(ctx)
        ctx.host_loads_party.assert_called_once_with(quick=True)
        ctx.hold_key.assert_any_call("client", "1", 0.1)
        # The guest returns as the character it played (the host kept it), not the one its solo game loaded.
        self.assertEqual([c for c in ctx.method_calls if c[0] in ("disconnect_client", "joins_with_world", "joins_picking")],
                         [call.disconnect_client(),
                          call.joins_picking("returns with its own favorites and effects", "kept", key="guest")])
        self.assertEqual(ctx.player_command.call_count, 10)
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
            reload.PersonalStates(ctx).expect_host_keeps_guest_sword()
        self.assertNotIsInstance(failure.exception, Inconclusive)


class SteamVisits(unittest.TestCase):
    def setUp(self):
        self.ctx = offline()
        self.host, self.guest = steam_games()
        self.ctx.actor_snapshot.return_value = dict(placement=dict(has_3d=True, disabled=False, position=[1, 2, 3]))
        self.visit = None
        for scenario in (guest_joins_by_invite, loaded_save_hosts_then_joins_friend, first_time_join_by_invite):
            friends = patch.object(scenario, "steam_friends",
                                   side_effect=lambda ctx, **kw: nullcontext(SteamFriends(ctx, None)))
            friends.start()
            self.addCleanup(friends.stop)

    def host_after(self, visit, **changes):
        """The host's Steam seat and world once the guest has gone."""
        row = dict(in_party=True, players=[], copies=[], world=visit["world"],
                   session=dict(state="hosting", lobby=visit["lobby"])) | changes
        self.ctx.steam_status.side_effect = lambda who: row
        self.ctx.host.read_status.return_value = dict(
            player_id=1, player=dict(has_3d=True), menus=["HUD Menu"], session=dict(world_ready=True), world={"20": {}})

    def arrival(self):
        self.ctx.steam_status.side_effect = [self.host, self.guest]
        return JoinActions.steam_arrival(self.ctx, 100, 300, 830)

    def test_party_panel_uses_character_names_from_the_opposite_roster_not_steam_personas(self):
        ctx = self.ctx
        visit = self.arrival()
        self.assertEqual((visit["host_name"], visit["guest_name"]), ("Prisoner", "Rinara"))
        self.assertEqual(checks.steam_problems(ctx.samples[0]["row"]), [])
        ctx.client_accepts_steam_invite.return_value = visit
        self.host_after(visit)
        ctx.session_ui.side_effect = [dict(system=[]), dict(party=["Rinara"]), dict(party=["Prisoner"])]
        guest_joins_by_invite.run(ctx)
        ctx.leave_steam.assert_called_once_with("client")
        ctx.session_ui.side_effect = [dict(system=[]), dict(party=["Rinara"])] + [dict(party=[self.host["name"]])] * 3
        with self.assertRaisesRegex(TestFailure, "Prisoner"):
            guest_joins_by_invite.run(ctx)
        ctx.leave_steam.assert_called_once_with("client")

    def test_a_host_that_keeps_the_guests_seat_or_closes_its_lobby_does_not_play_on(self):
        ctx = self.ctx
        visit = self.arrival()
        ctx.client_accepts_steam_invite.return_value = visit
        for changes in (dict(players=[{}]), dict(copies=[{}]), dict(session=dict(state="idle", lobby=visit["lobby"]))):
            self.host_after(visit, **changes)
            ctx.session_ui.side_effect = [dict(system=[]), dict(party=["Rinara"]), dict(party=["Prisoner"])]
            with self.subTest(changes=changes), self.assertRaisesRegex(TestFailure, "releases the guest"):
                guest_joins_by_invite.run(ctx)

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

    def test_hosting_alone_then_switching_lobbies_requires_a_new_announcement(self):
        ctx = self.ctx
        own = dict(players=[], player_id=1, session=dict(lobby=110))
        visit = self.arrival()
        ctx.invite_steam_friend.return_value = own
        ctx.client_accepts_steam_invite.return_value = visit
        ctx.player_record.return_value = dict(name="Rinara")
        self.host_after(visit)
        notice = "Rinara joined the party."
        with patch("coop_harness.actions.steam_visits.solo_save"), \
                patch("coop_harness.actions.steam_visits.solo_from_menu"):
            ctx.session_ui.side_effect = [dict(system=[]), dict(system=[notice])]
            loaded_save_hosts_then_joins_friend.run(ctx)
            ctx.session_ui.side_effect = [dict(system=[notice])] * 4
            with self.assertRaisesRegex(TestFailure, "chat says"):
                loaded_save_hosts_then_joins_friend.run(ctx)
            ctx.session_ui.side_effect = [dict(system=[]), dict(system=[notice])]
            ctx.invite_steam_friend.return_value = dict(own, session=dict(lobby=visit["lobby"]))
            with self.assertRaisesRegex(TestFailure, "stayed in its own lobby"):
                loaded_save_hosts_then_joins_friend.run(ctx)
        ctx.leave_steam.assert_called_once_with("client")


FACE = dict(name=NEW_CHARACTER_NAME, female=True, weight=51.0, race=0x13745)
TINT = dict(name="paint", color=4, alpha=.6)


class CreatedCharacters(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = offline()
        self.record = dict(tints=[TINT], items={"0:3C9FE": 1, "0:3CA00": 1, "0:F": 12}, key=KEPT["key"])
        ctx.player_record.return_value = self.record
        ctx.player_snapshot.return_value = ctx.actor_snapshot.return_value = dict(identity=FACE)
        ctx.form_save.return_value = dict(flags=16, data="0102")
        ctx.has_spell.return_value = True
        ctx.kept_records.return_value = {KEPT["key"]: FACE}
        self.face = dict(tints=[dict(TINT, alpha=.60001)], painted=True)
        ctx.player_command.side_effect = lambda who, request: (
            dict(count=1) if request["cmd"] == "guest_item_count" else self.face)
        self.rinara = CreatedCharacter(ctx, KEPT["key"], 41, (FACE, {16: "0102"}, [TINT]))

    def test_both_games_show_the_created_identity_sections_and_face(self):
        ctx = self.ctx
        self.rinara.expect_same_on_both_games()
        self.assertEqual(ctx.form_save.call_count, 3)
        self.assertEqual(checks.appearance_problems(ctx.samples[0]["row"]), [])
        ctx.actor_snapshot.return_value = dict(identity=dict(FACE, name="Host", race=1))
        ctx.player_record.return_value = dict(self.record, tints=[])
        with self.assertRaisesRegex(TestFailure, "host copy name.*race.*tints"):
            self.rinara.expect_same_on_both_games()
        ctx.actor_snapshot.return_value = {}
        ctx.player_record.return_value = self.record
        with self.assertRaisesRegex(Inconclusive, "name"):
            self.rinara.expect_same_on_both_games()

    def test_an_unpainted_copy_fails_after_the_base_agrees(self):
        self.face = dict(tints=[], painted=False)
        with self.assertRaisesRegex(TestFailure, "created face.*painted"):
            self.rinara.expect_same_on_both_games()

    def test_starting_clothes_are_read_on_the_guest_and_in_the_hosts_record_never_on_the_copy(self):
        ctx = self.ctx
        self.rinara.expect_starting_clothes()
        ctx.item_count.assert_not_called()
        self.assertEqual({c.args[0] for c in ctx.player_command.call_args_list}, {"host"})
        for items in ({}, {"0:3C9FE": 1, "0:3CA00": 2}, {"0:3C9FE": 1, "0:3CA00": 1, "0:12EB7": 1}):
            ctx.player_record.return_value = dict(self.record, items=items)
            with self.subTest(items=items), self.assertRaisesRegex(TestFailure, "starting kit"):
                self.rinara.expect_starting_clothes()
        ctx.player_record.return_value = self.record
        for count, verdict in ((0, TestFailure), (None, Inconclusive)):
            ctx.player_command.side_effect = lambda who, request: dict(count=count)
            with self.subTest(count=count), self.assertRaises(verdict) as error:
                self.rinara.expect_starting_clothes()
            self.assertIs(type(error.exception), verdict)

    def test_every_racial_spell_counts_in_each_game(self):
        self.rinara.expect_starting_spells()
        self.assertEqual(self.ctx.has_spell.call_count, 8)
        self.ctx.has_spell.side_effect = lambda who, actor, spell: not (who == "" and spell == 0xAA01E)
        with self.assertRaisesRegex(TestFailure, "host AA01E was False"):
            self.rinara.expect_starting_spells()

    def test_the_host_must_keep_the_created_name_under_the_created_id(self):
        self.rinara.expect_host_keeps()
        for kept in ({}, {KEPT["key"]: dict(FACE, name="Prisoner")}):
            self.ctx.kept_records.return_value = kept
            with self.subTest(kept=kept), self.assertRaisesRegex(TestFailure, "no record|Prisoner"):
                self.rinara.expect_host_keeps()

    def test_the_second_invite_selects_her_by_id_and_cannot_return_another_character(self):
        ctx = self.ctx
        visit = dict(key=KEPT["key"], copy=41, appearance=(FACE, {16: "0102"}, [TINT]), lobby=8, world=9)
        ctx.client_accepts_steam_invite.return_value = visit
        ctx.session_ui.return_value = dict(system=[])
        friends = nullcontext(SteamFriends(ctx, None))
        with patch.object(first_time_join_by_invite, "steam_friends", return_value=friends), \
                patch("coop_harness.actions.steam_visits.solo_save") as saves, \
                patch("coop_harness.actions.steam_visits.SteamVisit.expect_host_plays_on") as plays_on:
            first_time_join_by_invite.run(ctx)
            self.assertEqual(ctx.client_accepts_steam_invite.call_args_list, [call("new"), call("kept", key=visit["key"])])
            ctx.restart_client_at_main_menu.assert_called_once_with(steam=True)
            saves.console_save.assert_called_once()
            plays_on.assert_called_once_with()
        for changed in (dict(name="Prisoner"), dict(race=1), dict(female=False)):
            ctx.player_snapshot.return_value = dict(identity=dict(FACE, **changed))
            with self.subTest(changed=changed), self.assertRaisesRegex(TestFailure, next(iter(changed))):
                self.rinara.expect_returned()


class BroughtCharacter(unittest.TestCase):
    def setUp(self):
        self.before = dict(name="Ana", key="", items={reload.SWORD: 1})
        self.after = dict(self.before, key="0000000000000003")

    def problems(self, **after):
        return checks.brought_problems(dict(before=self.before, after=dict(self.after, **after), item=reload.SWORD,
                                            existing=[KEPT["key"]]))

    def test_a_brought_character_gets_a_fresh_id_and_keeps_its_name_and_sword(self):
        self.assertEqual(self.problems(), [])
        self.assertRegex(" ".join(self.problems(key=KEPT["key"], items={}, name="Prisoner")), "reused.*name.*count was 0")
        self.assertRegex(self.problems(items={reload.SWORD: 2})[0], "count was 2")
        with self.assertRaisesRegex(Missing, "items"):
            self.problems(items=None)
        self.before["items"] = {}
        with self.assertRaisesRegex(Missing, "to bring"):
            self.problems()

    def test_the_host_record_needs_the_same_name_level_perk_and_spell(self):
        record = dict(name="Ana", level=9, perks=[ARMSMAN], spells=[FIREBOLT_SPELL])
        expected = dict(name="Ana", level=9)

        def kept(row, keys=("3",)):
            return checks.kept_problems(dict(key="3", keys=list(keys), record=row), expected,
                                        perk=ARMSMAN, spell=FIREBOLT_SPELL)

        self.assertEqual(kept(record), [])
        self.assertEqual(len(kept(dict(record, level=1, perks=[], spells=[]))), 3)
        self.assertRegex(kept(None, keys=())[0], "no record")
        with self.assertRaises(Missing):
            kept(dict(record, perks=None))

    def test_the_whole_join_is_traced_and_the_character_compared_on_both_sides(self):
        ctx = offline()
        base = dict(name="Ana", gold=0, worn=2, favorites=0, globals=3, race=1, base="a", base_bytes=40, skills="b",
                    perks=[], spells=[], level=1)
        guest = dict(base, race=2, base="c", skills="d", level=9, gold=37, perks=[[1, 1]], spells=[2])
        sheets = iter([base, base, base, dict(guest, installed=True)])
        ctx.player_command.side_effect = lambda who, request: dict(installed=False, **next(sheets)) \
            if ctx.joins_picking.call_count == 0 else dict(dict(installed=False), **next(sheets))
        records = [self.before, self.after]
        ctx.player_record.side_effect = records
        record = dict(name="Ana", level=9, perks=[ARMSMAN], spells=[FIREBOLT_SPELL])
        ctx.kept_records.side_effect = [{KEPT["key"]: {}}, {self.after["key"]: record}]
        module = "coop_harness.actions.brought_character."
        with patch(module + "population"), patch(module + "visit_exit"), \
                patch(module + "arrival.prepare_guest", return_value=dict(guest, installed=False)), \
                patch(module + "arrival.healthy") as healthy, \
                patch.object(guest_brings_character_into_hosts_world, "watched_host") as watch:
            entered = guest_brings_character_into_hosts_world.run(ctx)
            healthy.assert_called_once_with(ctx)
        # --quit-to-desktop host compares the guest's solo game with this sheet.
        self.assertEqual((entered["guest"]["level"], entered["guest"]["gold"]), (9, 37))
        host = watch.return_value.__enter__.return_value
        self.assertEqual(host.method_calls, [call.expect_not_pushed(), call.expect_guest_on_spot()])
        ctx.joins_picking.assert_called_once_with("from its own game", "bring", name="Ana")
        self.assertFalse(ctx.cleanup_errors)


class ChangedLooks(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = offline()
        ctx.player_copy.return_value = 41
        ctx.race_panel.return_value = 0
        ctx.menus.return_value = {"HUD Menu"}
        ctx.takes_input.return_value = True
        self.identity = dict(name="Restyled", race=NORD_VAMPIRE_RACE)
        ctx.player_snapshot.return_value = ctx.actor_snapshot.return_value = dict(identity=self.identity)
        ctx.form_save.return_value = dict(flags=16, data="0102")
        self.face = dict(tints=[dict(name="paint", color=12, alpha=.5)], painted=True)
        ctx.player_command.return_value = self.face

    def test_the_host_sees_the_new_face_then_the_vampire(self):
        ctx = self.ctx
        guest_changes_looks_in_session.run(ctx)
        ctx.styles_character.assert_called_once()
        ctx.finishes_race_menu.assert_called_once()
        self.assertEqual(ctx.player_command.call_count, 4)
        ctx.player_command.side_effect = [self.face, self.face] + [self.face, dict(tints=[], painted=False)] * 3
        with self.assertRaisesRegex(TestFailure, "vampire change.*painted.*tints"):
            guest_changes_looks_in_session.run(ctx)
        self.assertEqual(ctx.rejoin_client.call_count, 2)

    def test_a_copys_own_stats_are_not_its_looks_and_a_wrong_face_still_fails(self):
        # 20261220-053448: the race menu marked the guest's base data, AI data and skills changed. The copy's base is
        # a fresh NPC with the owner's looks, so those three never match, and the name, face, sex and race did.
        looks = dict(own="aa", copy="aa")
        base = {"0x2": dict(own="30", copy="00"), "0x10": dict(own="0c", copy="00"),
                "0x200": dict(own="14", copy="05"), "0x20": looks, "0x800": looks}
        with patch.object(looks_actions, "base_view", return_value=base):
            guest_changes_looks_in_session.run(self.ctx)
        base["0x800"] = dict(own="aa", copy="bb")
        with patch.object(looks_actions, "base_view", return_value=base), \
                self.assertRaisesRegex(TestFailure, r"0x800 \(aa -> bb\)"):
            guest_changes_looks_in_session.run(self.ctx)

    def test_a_replaced_copy_passes_when_it_looks_right(self):
        self.ctx.player_copy.side_effect = [41, 42, 43]
        guest_changes_looks_in_session.run(self.ctx)
        self.assertEqual([c.args[1] for c in self.ctx.actor_snapshot.call_args_list], [42, 43])

    def test_the_old_name_race_or_no_copy_at_all_fails(self):
        for identity, error in ((dict(self.identity, name="Ana"), "host name was 'Ana'"),
                                (dict(self.identity, race=0x13746), "vampire change.*host race")):
            self.ctx.actor_snapshot.return_value = dict(identity=identity)
            with self.subTest(identity=identity), self.assertRaisesRegex(TestFailure, error):
                guest_changes_looks_in_session.run(self.ctx)
        self.ctx.player_copy.side_effect = [41, None, None, None]
        with self.assertRaisesRegex(TestFailure, "no guest copy"):
            guest_changes_looks_in_session.run(self.ctx)

    def test_an_unreadable_copy_is_inconclusive_and_the_guest_is_still_restored(self):
        self.ctx.actor_snapshot.return_value = {}
        with self.assertRaises(Inconclusive):
            guest_changes_looks_in_session.run(self.ctx)
        self.ctx.rejoin_client.assert_called_once()


class RaceMenuPresses(unittest.TestCase):
    def test_a_list_that_fills_after_its_category_opens_is_waited_for(self):
        # guest-changes-looks-in-session (12-17 14:33, 12-18 09:53): the head category's list read None once, right
        # after the category opened, and the step gave up with "missing initial value for War Paint".
        from .objects import Watch
        ctx = offline()
        ctx.press_until = lambda *args: JoinActions.press_until(ctx, *args)
        texts = iter([None, None, "Face Tint", "Face Tint", "War Paint"])
        ctx.race_panel.side_effect = lambda field: next(texts)
        JoinActions.race_option(ctx, "War Paint")
        ctx.tap_key.assert_called_once()
        # 20261220-045704: the head category's list stayed without a highlight for 5 s. Say what the list holds.
        ctx.race_panel.side_effect = lambda field: 0 if field.endswith("length") else None
        ctx.race_menu_state.return_value = "category 2.0 (Head)"
        with self.assertRaisesRegex(TestFailure, r"War Paint is highlighted: the menu shows a value.*"
                                                 r"\(0 sliders listed, filter None; category 2.0 \(Head\)\)"):
            JoinActions.press_until(ctx, "War Paint is highlighted", 0,
                                    Watch(ctx, lambda: ctx.race_panel("_SubList2.selectedEntry.text"), lambda t: t == "War Paint"))


class HostMotion(unittest.TestCase):
    def test_failed_join_still_stops_and_archives_the_trace(self):
        ctx = offline()
        ctx.player_snapshot.return_value = dict(placement=dict(position=[0, 0, 0]))
        ctx.log_trail.return_value = ([], 1)
        ctx.joins_with_world.side_effect = TestFailure("admission refused")
        frame = dict(id=20, position=[0, 0, 0], t=1)
        ctx.host.rpc.side_effect = [dict(ok=True), dict(ok=True, dropped=0, entries=[frame])]
        with tempfile.TemporaryDirectory() as folder, patch.object(arrival_trace, "TRACES", Path(folder)):
            with self.assertRaisesRegex(TestFailure, "admission refused"):
                with arrival_trace.watched_host(ctx) as host:
                    ctx.joins_with_world("arrives")
                    host.expect_not_pushed()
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
        with tempfile.TemporaryDirectory() as folder, patch.object(arrival_trace, "TRACES", Path(folder)), \
                patch.object(arrival_trace.time, "time", return_value=100):
            try:
                with arrival_trace.watched_host(ctx) as host:
                    host.expect_not_pushed()
            finally:
                self.assertTrue(ctx.host.rpc.call_args.args[0]["stop"])
                frames = json.loads(next(Path(folder).glob("*/bodies.json")).read_text())
                self.assertEqual([f["id"] for f in frames], [20, 20, 22, 20])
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
