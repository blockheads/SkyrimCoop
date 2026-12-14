"""Offline party panel, refusal, cancellation and solo return evidence."""
import tempfile
import unittest
from contextlib import nullcontext
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions import join as actions
from .actions.join import JoinActions
from .actions.session import SessionActions
from .checks import join as picks, session as panels, visits
from .common import ESCAPE_KEY, QUICKSAVE_KEY, TAB_KEY, TEST_PLUGIN
from .errors import Inconclusive, TestFailure
from .evidence import check
from .scenarios import arrival, create_guest, join, join_wait, session, visit_exit, visit_quit
from .test_join_evidence import offline
from .test_join_world import heartbeat
from .test_visit_quit import playing


class Panels(unittest.TestCase):
    def test_health_threshold_and_every_visible_row_field_are_replayed(self):
        ctx = offline()
        player = dict(host=True, name="Ana", health=.8999999761581421)
        member = dict(name="Ana", mood="moods/very-happy.png", badge="Host", dead=False, away=False, level="Level 4")
        ctx.game_state.return_value = dict(players=[player])
        ctx.session_ui.return_value = dict(members=[member])
        SessionActions.party_panel_shows_level(ctx, "guest", 4, "now")
        member.update(name="Bn", level="Level 3", badge="", mood="moods/neutral.png", dead=True, away=True)
        with self.assertRaisesRegex(TestFailure, "name.*badge.*away.*dead.*mood.*level"):
            SessionActions.party_panel_shows_level(ctx, "guest", 4, "now")
        sample = ctx.samples[-1]
        self.assertEqual(sample["differences"], panels.panel_problems(sample["row"], True, 4))
        self.assertEqual(ctx.game_state.call_count, ctx.session_ui.call_count)
        del member["mood"]
        ctx.session_ui.return_value = {}
        with self.assertRaisesRegex(Inconclusive, "members"):
            SessionActions.party_panel_shows_level(ctx, "guest", 4, "now")

    def test_unreadable_ui_cannot_prove_closed_chat_or_an_empty_roster(self):
        ctx = offline()
        game = ctx.game.return_value
        for broken in (dict(), dict(open=0), dict(open=False, draft="", system=[], party=[None])):
            game.rpc.side_effect = lambda request: dict(broken, request=request["request"], ok=True)
            with self.subTest(view=broken), self.assertRaisesRegex(Inconclusive, "session_ui"):
                JoinActions.session_ui(ctx, "guest")
        game.rpc.side_effect = lambda request: dict(ok=True, pending=True, request=request["request"])
        with self.assertRaisesRegex(Inconclusive, "no completed"):
            JoinActions.session_ui(ctx, "guest")

    def test_both_health_changes_are_restored_before_hot_reload(self):
        ctx = offline()
        ctx.player_health.return_value = 100
        ctx.game_state.side_effect = [dict(players=[dict(health=h)]) for h in (1, .8, 1, .8)]
        session.scenario_party_panel(ctx)
        self.assertEqual(ctx.party_panel_lists_the_other.call_args_list, [call("now"), call("after a hot reload")])
        calls = ctx.method_calls
        for who in ("", "client"):
            self.assertLess(calls.index(call.console_on(who, "player.restoreav health 20")), calls.index(call.reload_games()))

    def test_health_restore_error_keeps_the_original_panel_failure(self):
        ctx = offline()
        ctx.player_health.return_value = 100
        ctx.game_state.side_effect = [dict(players=[dict(health=h)]) for h in (1, .8, 1, .8)]
        ctx.console_on.side_effect = [None, None, OSError("restore"), None]
        ctx.party_panel_lists_the_other.side_effect = TestFailure("bad label")
        with self.assertRaisesRegex(TestFailure, "bad label"):
            session.scenario_party_panel(ctx)
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["restore"])
        self.assertEqual(ctx.console_on.call_count, 4)
        ctx.reload_games.assert_not_called()

    def test_levels_change_on_each_original_copy(self):
        ctx = offline()
        ctx.game_state.side_effect = [dict(level=n) for n in (10, 17, 18, 11)]
        ctx.player_copy.side_effect = [41, 41, 52, 52]
        ctx.actor_state.side_effect = [dict(identity=dict(level=n)) for n in (18, 11)]
        with patch.object(session, "_party_activity"):
            session.scenario_party_shows_levels(ctx)
        self.assertEqual(ctx.actor_state.call_args_list, [call("", 41), call("client", 52)])
        self.assertEqual([c.args[1] for c in ctx.party_panel_shows_level.call_args_list], [17, 18, 10, 11])

    def test_stack_walk_requires_the_native_return_address_on_both_games(self):
        ctx = offline()
        walk = dict(ends_at_stub=True, stub_return="0x1", frames=["0x2", "0x1"])
        ctx.player_command.return_value = walk
        session.scenario_stack_walk_stops_at_stub(ctx)
        ctx.player_command.side_effect = [dict(walk, frames=["0x1"]), dict(walk, ends_at_stub=False)]
        with self.assertRaisesRegex(TestFailure, "host.*stub.*client.*stub"):
            session.scenario_stack_walk_stops_at_stub(ctx)


class Refusals(unittest.TestCase):
    def test_copy_and_back_use_the_exact_current_full_party_refusal(self):
        ctx = offline()
        ctx.load_order_file.return_value.read_bytes.return_value = b"own"
        ctx.game_state.return_value = dict(online=False)
        ctx.menu_var.side_effect = [0, "main", "main"]
        ctx.player_command.return_value = dict(request="attempt")
        panel = dict(state="refused", reason="refused", message="The party is full.")
        ctx.guest.read_status.side_effect = [dict(session=dict(request=req, port=1234), game=dict(join=panel))
                                             for req in ("older", "attempt")]
        ctx.ui_element.side_effect = [dict(shown=True, text=panel["message"]), dict(shown=False)]
        ctx.guest.rpc.side_effect = [dict(ok=True, text="reason refused"),
                                     dict(ok=True, text="reason refused\nmessage The party is full.")]
        with patch.object(session, "StandInHost", return_value=nullcontext(1234)):
            session.scenario_join_panel_shows_refusal(ctx)
        self.assertEqual(ctx.guest.read_status.call_count, 2)
        self.assertEqual(ctx.guest.rpc.call_count, 2)
        self.assertEqual([c.args[1] for c in ctx.clicks_ui.call_args_list], ["copy", "back"])
        ctx.restart_client.assert_called_once_with(b"own", dropped=False)
        ctx.rejoin_client.assert_called_once()

    def test_no_menu_reading_cannot_prove_clicks_were_ignored(self):
        ctx = offline()
        ctx.menu_var.side_effect = [0, None]
        with self.assertRaisesRegex(Inconclusive, "main menu"):
            session.scenario_join_panel_shows_refusal(ctx)
        ctx.player_command.assert_not_called()
        ctx.rejoin_client.assert_called_once()

    def test_plugin_refusal_needs_a_new_host_line_and_a_real_empty_roster(self):
        msg = "Ana couldn't join: their plugins differ from yours (1 difference)."
        for roster, old, leftover, error in (([], False, False, None), ([], False, True, None),
                                             (None, False, False, Inconclusive), ([], True, False, TestFailure)):
            with self.subTest(roster=roster, old=old, leftover=leftover), tempfile.TemporaryDirectory() as temp:
                ctx = offline()
                data = Path(temp, "Data")
                data.mkdir()
                ctx.load_order_file.return_value.read_bytes.return_value = b"own"
                ctx.empty_plugin.return_value = b"empty"
                if leftover:
                    (data / TEST_PLUGIN).write_bytes(b"empty")
                ctx.session_port.return_value = 19
                ctx.client_joins.return_value = "a join 19"
                ctx.game_state.return_value = dict(players=roster)
                ctx.system_chat.side_effect = [[msg] if old else [], [msg], [msg], [msg]]
                ctx.guest.read_status.return_value = dict(session=dict(port=19, request="a join 19"), game=dict(
                    join=dict(state="refused", reason="mods_differ", details=[f"extra {TEST_PLUGIN}"])))
                ctx.join_status.return_value = dict(state="joined")
                with patch.object(session, "GAME", Path(temp)), self.assertRaises(error) if error else nullcontext():
                    session.scenario_join_refused_plugins_differ(ctx)
                self.assertEqual(list(data.iterdir()), [data / TEST_PLUGIN] if leftover else [])
                self.assertEqual(ctx.restart_client.call_args, call(b"own", dropped=False))
                ctx.client_joins.assert_called_once_with(19)

    def test_preexisting_plugin_is_never_overwritten_or_adopted_for_cleanup(self):
        ctx = offline()
        with tempfile.TemporaryDirectory() as temp, patch.object(session, "GAME", Path(temp)):
            plugin = Path(temp, "Data", TEST_PLUGIN)
            plugin.parent.mkdir()
            plugin.write_bytes(b"existing")
            with self.assertRaisesRegex(Inconclusive, "Already present"):
                session.scenario_join_refused_plugins_differ(ctx)
            self.assertEqual(plugin.read_bytes(), b"existing")
        ctx.restart_client.assert_not_called()

    def test_guest_saving_proves_both_door_autosaves_and_the_host_control(self):
        ctx = offline()
        ctx.guest.read_status.return_value = heartbeat()
        ctx.save_files.side_effect = [{"old"}, {"old"}]
        with patch.object(join, "_guest_chat") as chat, patch.object(join, "_host_can_save") as host:
            join.scenario_guest_cannot_save(ctx)
            self.assertEqual([c.args[1] for c in chat.call_args_list],
                             ["the start of the visit", "console save", "quicksave", "first door autosave", "second door autosave"])
            self.assertEqual(chat.call_args.kwargs, {"expected": 0})
            ctx.press_key.assert_called_once_with("client", QUICKSAVE_KEY)
            self.assertEqual(ctx.travel.call_count, 2)
            host.assert_called_once()
            ctx.save_files.side_effect = [{"old"}, {"old", "guest.ess"}]
            with self.assertRaisesRegex(TestFailure, "wrote guest.ess"):
                join.scenario_guest_cannot_save(ctx)
            host.assert_called_once()

    def test_load_refusal_needs_the_same_visit_after_both_attempts(self):
        for world in (47, 48):
            ctx = offline()
            ctx.guest.read_status.side_effect = [heartbeat(), heartbeat(), heartbeat(world=world)]
            ctx.journal_character_rows.return_value = dict(rows=[], saves=0)
            ctx.menus.return_value = {"HUD Menu"}
            ctx.takes_input.return_value = True
            with patch.object(join, "_guest_chat"), patch.object(join, "_guest_load_files", return_value=nullcontext("Save")), \
                    self.assertRaisesRegex(TestFailure, "world") if world == 48 else nullcontext():
                join.scenario_guest_cannot_load(ctx)
            ctx.console_on.assert_called_once_with("client", "load Save")
            ctx.press_key.assert_called_once()

    def test_guest_load_uses_the_requested_name_and_removes_only_the_planted_files(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            checkpoint, quick = folder / "host.ess", folder / "Quick.ess"
            for path in (checkpoint, quick):
                path.write_bytes(b"saved")
                path.with_suffix(".skse").write_bytes(b"cosave")
            ctx = offline()
            ctx.save_game.return_value = checkpoint
            ctx.make_host_quicksave.return_value = quick
            ctx.saves_written.side_effect = lambda path: path.exists
            ctx.save_file.side_effect = lambda _, name: folder / f"guest_{name}.ess"
            with self.assertRaisesRegex(TestFailure, "Journal Load still lists"):
                with join._guest_load_files(ctx) as name:
                    self.assertEqual(ctx.save_game.call_args, call("", name))
                    self.assertEqual((folder / f"guest_{name}.ess").read_bytes(), b"saved")
                    self.assertEqual((folder / "guest_Quick.skse").read_bytes(), b"cosave")
                    check(ctx, "guest Journal", dict(rows=["0BADF00D"], saves=0), picks.guest_listing)
            self.assertCountEqual(folder.iterdir(), [quick, quick.with_suffix(".skse")])
            self.assertFalse(ctx.cleanup_errors)

    def test_empty_journal_must_have_a_readable_length_on_the_right_page(self):
        for length in (0, None, -1, False):
            ctx = offline()
            value = lambda path: 17 if path == "iCurrentState" else length
            with self.subTest(length=length), patch.object(JoinActions, "open_journal_load", return_value=value), \
                    patch.object(actions, "_close_journal") as close:
                if type(length) is int and length == 0:
                    self.assertEqual(JoinActions.journal_character_rows(ctx, "client"), {"saves": None, "rows": []})
                else:
                    with self.assertRaisesRegex(Inconclusive, "unreadable"):
                        JoinActions.journal_character_rows(ctx, "client")
                close.assert_called_once_with(ctx, "client")

    def test_crash_during_journal_scan_cannot_be_mistaken_for_an_empty_list(self):
        ctx = offline()
        ctx.wait_for = Mock(side_effect=[17, 17, TestFailure("crash")])
        with patch.object(JoinActions, "open_journal_load"), patch.object(actions, "_close_journal"), \
                self.assertRaisesRegex(TestFailure, "crash"):
            JoinActions.journal_character_rows(ctx, "guest")


def character(level=1, gold=0, **extra):
    return dict(dict(name="Ana", level=level, gold=gold, race=10, worn=2, stacks=2, base="solo", skills="own",
                     base_bytes=45, globals=3, perks=[[0x0200D83A, 1]], spells=[0x02012CCC], favorites=0, installed=False),
                **extra)


class InnVisits(unittest.TestCase):
    def test_real_arrival_entry_requires_the_host_world_and_both_original_sheets(self):
        for world, changed in ((43, False), (41, False), (43, True)):
            ctx = offline()
            start = dict(player_id=0, player=dict(has_3d=True), session=dict(state="idle", world_ready=True))
            host, guest = character(), character(2)
            made = character(9, 37, base="new", skills="alchemy", race=20, spells=guest["spells"] + [3],
                             perks=guest["perks"] + [[4, 1]])
            after = dict(made, installed=True)
            if changed:
                after.update(level=1, skills="wrong", gold=0)
            ctx.player_command.side_effect = [start, start, host, guest, made, host, after]
            ctx.start_session.side_effect = [dict(world=43, port=75), dict(world=world, port=75, transfer=True)]
            with self.subTest(world=world, changed=changed), patch.object(arrival, "healthy") as healthy:
                if world != 43 or changed:
                    with self.assertRaisesRegex(TestFailure, "level.*gold.*skills" if changed else "world was 41"):
                        arrival.run(ctx)
                    healthy.assert_not_called()
                else:
                    self.assertEqual(arrival.run(ctx), {"host": host, "guest": after})
                    healthy.assert_called_once_with(ctx)
                self.assertEqual(ctx.start_session.call_count, 2)
                self.assertEqual(ctx.console_on.call_count, 6)

    def test_create_guest_rejects_a_replaced_admission_even_with_the_same_world(self):
        for request in ("new create 42", "old create 42"):
            ctx = offline()
            ctx.menus.return_value = {"HUD Menu"}
            ctx.takes_input.return_value = True
            pending = dict(state="creating", request="new create 42")
            ctx.start_session.side_effect = [dict(port=42, world=100), pending]
            made = character(name=create_guest.NEW_CHARACTER_NAME, race=create_guest.KHAJIIT_RACE)
            session = dict(request=request, world=100, transfer=True, state="ready")
            ctx.player_command.side_effect = [dict(session=session), dict(made, installed=True)]
            ctx.console_number.return_value = 1
            with self.subTest(request=request), patch.object(create_guest.population, "fresh"), \
                    patch.object(create_guest, "customize"), patch.object(create_guest, "created", return_value=made), \
                    patch.object(create_guest.native_save, "wait_world", return_value=100), \
                    patch.object(create_guest.arrival, "healthy") as healthy:
                if request == pending["request"]:
                    self.assertEqual(create_guest.run(ctx)["name"], made["name"])
                    healthy.assert_called_once()
                else:
                    with self.assertRaisesRegex(TestFailure, "request was 'old"):
                        create_guest.run(ctx)
                    healthy.assert_not_called()
                self.assertEqual(ctx.start_session.call_count, 2)

    def test_incomplete_sheets_do_not_count_as_matching_characters(self):
        for change in (dict(level=False), dict(base=""), dict(skills=None), dict(gold=None)):
            ctx = offline()
            record = character(**change)
            ctx.player_command.return_value = record
            with self.subTest(change=change), self.assertRaises(Inconclusive):
                visit_exit.same_character(ctx, "guest", record, installed=False)

    def test_animation_requires_the_right_two_models_and_no_visible_solo_chicken(self):
        ctx = offline()
        def actor(seat):
            return dict(subject=(1 << 32) | seat, mode="copy", ready=True, base=10, registration=1,
                        model=True, dead=False, root=[0, 0, 0], graph_tick=1, looks=True, hands=True,
                        state=True, outfit=True, process=True)

        ctx.player_command.side_effect = [dict(actors=[actor(7)]), dict(actors=[actor(1)])]
        arrival.healthy(ctx, 7, no_chicken=True)
        bird = dict(base=arrival.population.CHICKEN, model=True, form=10, subject=30)
        ctx.player_command.side_effect = [dict(actors=[dict(actor(7), graph_tick=0), bird]),
                                         dict(actors=[dict(actor(1), hands=False, process=False)])] * 3
        with self.assertRaisesRegex(TestFailure, "playback.*chicken.*hands.*process"):
            arrival.healthy(ctx, 7, no_chicken=True)

    def test_tab_escape_and_tab_are_distinct_controls_and_cancel_preserves_both_counts(self):
        ctx = offline()
        ctx.session_port.return_value = 2468
        ctx.talking_to.return_value = True
        prompt = dict(shown=True, text="Waiting for the host&#39;s game to save. Press Esc to cancel.")
        ctx.ui_element.side_effect = [dict(shown=True, text="1. Ana"), prompt, prompt]
        offer = dict(heartbeat(), game=dict(join=dict(state="choosing_character", visible=True,
                           characters=[dict(kind="bring", name="Ana", key="0000000000000001")])))
        wait = dict(heartbeat(), game=dict(join=dict(state="receiving_world", visible=True)))
        ctx.guest.read_status.side_effect = [offer, wait, wait, wait]
        returned = dict(heartbeat("idle", state="failed", world=0, transfer=False), ok=True, player_id=0,
                        line=dict(online=False))
        returned["session"].update(active=False, error="join cancelled or refused")
        returned["game"]["join"]["visible"] = False
        ctx.game.return_value.rpc.return_value = returned
        ctx.menus.return_value = {"TweenMenu"}
        ctx.player_command.side_effect = [character(), dict(request="current"), character()]
        with patch.object(join_wait.population, "fresh"):
            join_wait.run(ctx)
        self.assertEqual(ctx.tap_key.call_args_list,
                         [call("client", 2), call("guest", TAB_KEY), call("guest", ESCAPE_KEY), call("guest", TAB_KEY)])
        self.assertEqual(visits.cancellation_problems(returned, "current"), [])
        self.assertTrue(visits.cancellation_problems(returned, "stale"))
        ctx.menus.assert_called_once_with("guest")
        ctx.guest.read_status.side_effect = [offer, wait, wait, dict(wait, menus=["HUD Menu", "TweenMenu"])]
        ctx.ui_element.side_effect = [dict(shown=True, text="1. Ana"), prompt, prompt]
        ctx.player_command.side_effect = [character(), dict(request="current")]
        ctx.tap_key.reset_mock()
        with patch.object(join_wait.population, "fresh"), self.assertRaisesRegex(TestFailure, "Tab opened"):
            join_wait.run(ctx)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", 2), call("guest", TAB_KEY)])

    def test_second_visit_selects_the_prior_character_only_for_return_guest(self):
        for run, reuse in ((visit_exit.run, False), (visit_exit.return_guest, True)):
            ctx = offline()
            ctx.game_process.side_effect = [10, 11]
            ctx.player_command.return_value = character()
            ctx.menus.return_value = {"HUD Menu"}
            ctx.takes_input.return_value = True
            actor = dict(form=visit_exit.population.ORGNAR, base=1, model=True, mode="local", dead=False, root=[1, 2, 3])
            prior = (79, character(9, 60))
            with self.subTest(reuse=reuse), patch.object(visit_exit.population, "fresh"), \
                    patch.object(visit_exit, "profiles"), patch.object(visit_exit, "solo_records"), \
                    patch.object(visit_exit, "_actors", return_value=[actor]), \
                    patch.object(visit_exit, "_local_bird", return_value=0xFF000003) as bird, \
                    patch.object(visit_exit, "visit", return_value=prior) as visit:
                run(ctx)
                self.assertEqual([c.kwargs for c in visit.call_args_list], [
                    dict(level=9, host_menu=False, returning=None),
                    dict(level=12, host_menu=True, returning=prior if reuse else None)])
                self.assertEqual(bird.call_args_list, [call(ctx), call(ctx, 0xFF000003), call(ctx, 0xFF000003)])

    def test_host_record_changes_gold_for_the_same_full_guest_id(self):
        ctx = offline()
        identity = 2**60 + 17
        guest = dict(id=identity, level=9, gold=60)
        host = dict(id=33, level=1, gold=0)
        records = dict(player=33, characters=[host, guest])
        ctx.player_command.return_value = records
        counts = dict(level=9, gold=60)
        self.assertEqual(visit_exit._recorded(ctx, counts, identity), identity)
        ctx.player_command.return_value = dict(records, characters=[host, dict(guest, id=17)])
        with self.assertRaisesRegex(TestFailure, "found .17."):
            visit_exit._recorded(ctx, counts, identity)
        self.assertEqual(ctx.samples[-1]["differences"], visits.record_problems(ctx.samples[-1]["row"]))

    def test_quit_confirmation_cannot_use_a_replaced_admission_or_world(self):
        ctx = offline()
        pair = {"host": playing(False), "guest": playing(True)}
        ctx.player_command.side_effect = [*pair.values(), pair["host"],
                                        dict(pair["guest"], session=dict(pair["guest"]["session"], request="old", world=75))]
        self.assertEqual(visit_quit.current_visit(ctx), pair)
        with self.assertRaisesRegex(TestFailure, "request.*world"):
            visit_quit.current_visit(ctx, pair)

    def test_missing_live_status_is_distinct_from_a_still_visible_return_notice(self):
        ctx = offline()
        rpc = ctx.game.return_value.rpc
        rpc.return_value = None
        with self.assertRaisesRegex(Inconclusive, "no live status"):
            visit_exit.wait_status(ctx, "guest", "notice gone", lambda row: True)
        rpc.return_value = playing(True)
        with self.assertRaisesRegex(TestFailure, "no session closure") as error:
            rpc.side_effect = [playing(True), dict(lines=[])] * 3
            visit_exit.wait_status(ctx, "guest", "notice gone", lambda row: [], closed_since=3)
        self.assertNotIsInstance(error.exception, Inconclusive)
        self.assertEqual(ctx.samples[-1]["row"]["closed_since"], 3)
        self.assertFalse(ctx.cleanup_errors)
