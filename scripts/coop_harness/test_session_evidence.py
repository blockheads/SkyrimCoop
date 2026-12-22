"""Offline party panel, refusal, cancellation and solo return evidence."""
import html
import tempfile
import unittest
from contextlib import nullcontext
from pathlib import Path
from unittest.mock import Mock, call, patch

from .checks.population import CHICKEN
from .actions import join as actions
from .actions.join import JoinActions
from .actions.session import SessionActions
from .checks import Missing, session as panels
from .common import TEST_PLUGIN
from .errors import Inconclusive, TestFailure
from .actions import party_panel, refused_join
from .actions import arrival, visit_exit, visit_quit
from .offline import offline
from .scenarios.session import join_refused_plugins_differ as refusal_scenario, party_panel as panel_scenario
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

    def listed(self):
        """Two level 10 and 17 players, each seen as one standing copy by the other game."""
        ctx = offline()
        self.levels, self.health = {"": 10, "client": 17}, {"": 1, "client": 1}
        self.copies = {"": 41, "client": 52}
        other = {"": "client", "client": ""}
        ctx.player_health.return_value = 100
        ctx.game_state.side_effect = lambda game: dict(level=self.levels[game], players=[dict(health=self.health[other[game]])])
        ctx.player_copy.side_effect = lambda game: self.copies[game]
        ctx.actor_state.side_effect = lambda game, copy: dict(identity=dict(level=self.levels[other[game]]))

        def console(game, line):
            if "damageav" in line:
                self.health[game] = .8
            elif "restoreav" in line:
                self.health[game] = 1
            elif line == "player.advlevel":
                self.levels[game] += 1

        ctx.console_on.side_effect = console
        return ctx

    def test_both_health_changes_are_restored_before_hot_reload(self):
        ctx = self.listed()
        with patch.object(party_panel.PartyList, "_expect_row") as row:
            panel_scenario.run(ctx)
        self.assertEqual(ctx.party_panel_lists_the_other.call_args_list, [call("while hurt"), call("after a hot reload")])
        calls = ctx.method_calls
        for game in ("", "client"):
            self.assertLess(calls.index(call.console_on(game, "player.restoreav health 20")), calls.index(call.reload_games()))
        ctx.console_on.assert_called_with("client", "player.kill")
        self.assertEqual([c.args[:2] for c in row.call_args_list], [("guest", True), ("guest", False)])

    def test_health_restore_error_keeps_the_original_panel_failure(self):
        ctx = self.listed()
        hurt = ctx.console_on.side_effect

        def console(game, line):
            if game == "client" and "restoreav" in line:
                raise OSError("restore")
            hurt(game, line)

        ctx.console_on.side_effect = console
        ctx.party_panel_lists_the_other.side_effect = TestFailure("bad label")
        with self.assertRaisesRegex(TestFailure, "bad label"):
            panel_scenario.run(ctx)
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["restore"])
        self.assertEqual(ctx.console_on.call_count, 4)
        ctx.reload_games.assert_not_called()

    def test_a_drop_the_other_game_never_sees_cannot_stand_for_activity(self):
        ctx = self.listed()
        ctx.console_on.side_effect = None
        with self.assertRaises(Inconclusive), party_panel.PartyList(ctx).hurt("guest"):
            self.fail("the list was read without a visible change")
        self.assertEqual(ctx.console_on.call_args, call("client", "player.restoreav health 20"))

    def test_levels_change_on_each_original_copy(self):
        ctx = self.listed()
        party = party_panel.PartyList(ctx)
        for player in ("guest", "host"):
            panel_scenario.new_level_is_listed(party, player)
        self.assertEqual(ctx.actor_state.call_args_list, [call("", 41), call("client", 52)])
        self.assertEqual([c.args for c in ctx.party_panel_shows_level.call_args_list],
                         [("", 17, "now"), ("", 18, "now"), ("client", 10, "now"), ("client", 11, "now")])

    def test_a_replaced_copy_at_the_right_level_fails(self):
        ctx = self.listed()
        party = party_panel.PartyList(ctx)
        party.levels_up("guest")
        self.copies[""] = 43
        with self.assertRaisesRegex(TestFailure, "copy was 43"):
            party.expect_copy_levels_up("guest")

    def test_an_unreadable_level_or_absent_copy_stops_before_the_level_command(self):
        ctx = self.listed()
        self.levels["client"] = None
        with self.assertRaisesRegex(Inconclusive, "starting levels"):
            party_panel.PartyList(ctx)
        self.levels["client"], self.copies[""] = 17, None
        with self.assertRaisesRegex(Inconclusive, "no copy"):
            party_panel.PartyList(ctx).levels_up("guest")
        ctx.console_on.assert_not_called()

    def test_death_needs_a_dead_roster_and_a_dead_label_not_two_that_agree_on_life(self):
        def row(health, **label):
            return dict(players=[dict(name="Ana", host=False, health=health)], members=[dict(dict(
                name="Ana", badge="", away=False, dead=health == 0, mood=f"moods/{'very-happy' if health else 'dead'}.png", level="Level 4"), **label)])

        self.assertEqual(panels.life_problems(row(0), False, True) + panels.life_problems(row(1), False, False), [])
        self.assertTrue(panels.life_problems(row(1), False, True))
        self.assertTrue(panels.life_problems(row(0), False, False))
        self.assertTrue(panels.life_problems(row(0, dead=False), False, True))
        with self.assertRaises(Missing):
            panels.life_problems(dict(members=[]), False, True)


class Refusals(unittest.TestCase):
    MODS = "Match the host's plugins and load order (1 difference)."
    FULL = "The host is loading or the party is full. Try joining again."

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        temp = folder.name
        self.plugin = Path(temp, "Data", TEST_PLUGIN)
        self.plugin.parent.mkdir()
        for target, value in (("GAME", Path(temp)), ("StandInHost", lambda ctx, mode: nullcontext(1234))):
            patcher = patch.object(refused_join, target, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        ctx = self.ctx = offline()
        self.order = ctx.load_order_file.return_value
        self.order.read_bytes.return_value = b"*own.esp\n"
        ctx.empty_plugin.return_value = b"empty"
        ctx.session_port.return_value = 19
        self.chat, self.players, self.attempts = ["hello"], [], 0
        self.answers = {19: dict(state="refused", reason="mods_differ", message=self.MODS,
                                 details=[f"Only the guest loads {TEST_PLUGIN}."]),
                        1234: dict(state="refused", reason="refused", message=self.FULL)}
        self.panel = self.clipboard = None
        ctx.menu_var.side_effect = lambda game, menu, path: 0 if path.endswith("index") else "main"
        ctx.player_command.side_effect = self.join
        ctx.guest.read_status.side_effect = lambda live: self.status
        ctx.system_chat.side_effect = lambda game: list(self.chat)
        ctx.clicks_ui.side_effect = self.click
        ctx.ui_element.side_effect = lambda game, name: (
            dict(shown=self.panel is not None) if name == "join-panel" else
            dict(shown=True, text=html.escape(self.panel["message"])))
        ctx.guest.rpc.side_effect = lambda request: dict(ok=True, text=self.clipboard)
        ctx.game_state.side_effect = lambda game: dict(online=False, hosting=True, players=self.players)
        ctx.join_status.return_value = dict(state="joined")

    def join(self, game, request):
        self.attempts += 1
        self.panel = self.answers[request["port"]]
        attempt = f"attempt {self.attempts}"
        self.status = dict(session=dict(request=attempt, port=request["port"]), game=dict(join=self.panel))
        if request["port"] == 19:
            self.chat.append(f"A guest couldn't join. {self.panel['message']}")
        return dict(request=attempt)

    def click(self, what, element):
        if element == "copy":
            self.clipboard = "\n".join([f"reason {self.panel['reason']}", f"message {self.panel['message']}",
                                        *(f"detail {d}" for d in self.panel.get("details", []))])
        else:
            self.panel = None

    def run_scenario(self):
        refusal_scenario.run(self.ctx)

    def test_both_refusals_are_explained_at_the_main_menu_and_the_matching_guest_joins(self):
        self.run_scenario()
        ctx = self.ctx
        self.order.write_bytes.assert_called_once_with(f"*own.esp\n*{TEST_PLUGIN}\n".encode())
        self.assertEqual([c.args[1] for c in ctx.clicks_ui.call_args_list], ["copy", "back"] * 2)
        self.assertEqual([c.args[1]["port"] for c in ctx.player_command.call_args_list], [19, 1234])
        steps = [c[0] for c in ctx.method_calls]
        self.assertLess(steps.index("restart_client_at_main_menu"), steps.index("player_command"))
        self.assertLess(steps.index("restart_client"), steps.index("rejoin_client"))
        ctx.restart_client.assert_called_once_with(b"*own.esp\n", dropped=False)
        self.assertFalse(self.plugin.exists())
        self.assertEqual(ctx.cleanup_errors, [])

    def test_each_wrong_explanation_fails_and_the_host_order_still_returns(self):
        def wrong(port, **change):
            return lambda: self.answers[port].update(change)

        def stale_chat():
            self.chat[:] = [f"A guest couldn't join. {self.MODS}"]
            self.ctx.system_chat.side_effect = lambda game: list(self.chat[:1])

        def hidden():
            self.ctx.ui_element.side_effect = lambda game, name: dict(shown=False, text="")

        def no_back():
            click = self.ctx.clicks_ui.side_effect
            self.ctx.clicks_ui.side_effect = lambda what, element: click(what, element) if element == "copy" else None

        def short_copy():
            self.ctx.guest.rpc.side_effect = lambda request: dict(ok=True, text="reason mods_differ")

        for breaks, why in ((wrong(19, details=["Only the guest loads Other.esp."]), "details"),
                            (wrong(19, reason="refused"), "reason"), (wrong(19, message="No."), "message"),
                            (wrong(19, message=self.MODS.replace("1 difference", "2 differences")), "1 difference"),
                            (wrong(1234, message="No."), "full party message"), (wrong(19, state="joined"), "state was 'joined'"),
                            (stale_chat, "chat"), (lambda: self.players.append("Rin"), "players"),
                            (hidden, "hidden"), (no_back, "shown"), (short_copy, "message Match.*detail Only")):
            self.setUp()
            breaks()
            with self.subTest(why=why), self.assertRaisesRegex(TestFailure, why) as failure:
                self.run_scenario()
            self.assertIs(type(failure.exception), TestFailure)
            self.ctx.restart_client.assert_called_once_with(b"*own.esp\n", dropped=False)
            self.ctx.rejoin_client.assert_not_called()
            self.assertFalse(self.plugin.exists())

    def test_missing_answers_menus_and_rosters_prove_nothing(self):
        def no_menu():
            self.ctx.menu_var.side_effect = lambda game, menu, path: 0 if path.endswith("index") else None

        def older_answer():
            self.ctx.guest.read_status.side_effect = lambda live: dict(game={})

        def no_roster():
            self.players = None

        def no_clipboard():
            self.ctx.guest.rpc.side_effect = lambda request: None

        for breaks, why in ((no_menu, "main menu"), (older_answer, "session"), (no_roster, "players"), (no_clipboard, "clipboard")):
            self.setUp()
            breaks()
            with self.subTest(why=why), self.assertRaisesRegex(Inconclusive, why):
                self.run_scenario()
            self.ctx.restart_client.assert_called_once()

    def test_admission_cannot_be_hidden_by_a_later_refusal(self):
        def answer(live):
            if self.ctx.guest.read_status.call_count == 1:
                return dict(self.status, game=dict(join=dict(state="joined")))
            return self.status

        self.ctx.guest.read_status.side_effect = answer
        with self.assertRaisesRegex(TestFailure, "state was 'joined'"):
            self.run_scenario()

    def test_an_older_attempts_refusal_is_not_this_ones_answer(self):
        answer = dict(request="older", port=19, join=dict(state="refused"), attempt=dict(request="attempt 1", port=19))
        self.assertTrue(panels.join_answered(answer))
        self.assertEqual(panels.join_answered(dict(answer, request="attempt 1")), [])

    def test_our_leftover_plugin_is_used_and_left_but_a_players_own_is_never_touched(self):
        self.plugin.write_bytes(b"empty")
        self.run_scenario()
        self.assertEqual(self.plugin.read_bytes(), b"empty")
        self.setUp()
        self.plugin.write_bytes(b"existing")
        with self.assertRaisesRegex(Inconclusive, "Already present"):
            self.run_scenario()
        self.assertEqual(self.plugin.read_bytes(), b"existing")
        self.ctx.stop_game.assert_not_called()
        self.ctx.restart_client.assert_not_called()


class KilledGames(unittest.TestCase):
    def test_a_killed_guest_is_waited_for_past_the_links_silence_limit(self):
        # A killed game says no goodbye: the host knows the link lost 30 to 60 s later (Net::kSilenceMs, 43.5 s
        # measured on loopback), so the old 40 s waits would end first.
        from .actions import session as module
        from .common import KILLED_GAME_DROP
        self.assertGreater(KILLED_GAME_DROP, 60)
        for restart in (lambda ctx: SessionActions.restart_client(ctx, b"*own.esp\n"),
                        lambda ctx: JoinActions.restart_client_at_main_menu(ctx)):
            ctx = offline()
            with self.subTest(restart=restart), patch.object(module, "host_alone") as waited, \
                    patch.object(actions, "host_alone") as joined:
                restart(ctx)
                calls = waited.call_args_list + joined.call_args_list
                self.assertEqual([c.args[2] for c in calls], [KILLED_GAME_DROP])


class GuestJournal(unittest.TestCase):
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
        bird = dict(base=CHICKEN, model=True, form=10, subject=30)
        ctx.player_command.side_effect = [dict(actors=[dict(actor(7), graph_tick=0), bird]),
                                         dict(actors=[dict(actor(1), hands=False, process=False)])] * 3
        with self.assertRaisesRegex(TestFailure, "playback.*chicken.*hands.*process"):
            arrival.healthy(ctx, 7, no_chicken=True)

    def test_the_copy_checked_is_the_seat_the_guest_holds_now(self):
        # guest-picks-character-at-join 20261220-100257: the new character rejoined as player 5, not 2.
        def actor(seat):
            return dict(subject=(1 << 32) | seat, mode="copy", ready=True, base=10, registration=1,
                        model=True, dead=False, root=[0, 0, 0], graph_tick=1, looks=True, hands=True,
                        state=True, outfit=True, process=True)

        for shown, status, error in ((5, dict(player_id=5), None), (2, dict(player_id=5), "copy of seat 5"),
                                     (5, {}, "player_id"), (1, dict(player_id=1), "not a guest's")):
            ctx = offline()
            ctx.game.return_value.rpc.return_value = status
            ctx.player_command.side_effect = lambda who, request, shown=shown: dict(
                actors=[actor(shown if who == "host" else 1)])
            with self.subTest(shown=shown, status=status):
                if error is None:
                    arrival.healthy(ctx)
                else:
                    with self.assertRaisesRegex((TestFailure, Inconclusive), error):
                        arrival.healthy(ctx)

    def test_a_guest_in_another_world_is_not_visiting_this_host(self):
        ctx = offline()
        ctx.start_session.return_value = dict(request="host", port=75, world=43)
        ctx.player_command.side_effect = lambda who, request: character() if request["cmd"] == "character" else dict(
            session=dict(request="visit", port=75, world=41, transfer=True))
        with patch.object(visit_exit.InnGuest, "_local_chicken"), patch.object(visit_exit, "wait_status"):
            guest = visit_exit.InnGuest(ctx)
            guest.solo = character(9, 37)
            with self.assertRaisesRegex(TestFailure, "world was 41"):
                guest.joins_with_solo_character()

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
