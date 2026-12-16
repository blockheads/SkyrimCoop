"""Direct local visits through the character menu, without a running game."""
import argparse
import unittest
from unittest.mock import Mock, call, patch

from .actions import character_picks, join_wait
from .actions.actors import ActorsActions
from .actions.join import JoinActions
from .actions.session import SessionActions
from .checks import Missing, join as joins, visits
from .common import ENTER_KEY, ESCAPE_KEY, NEW_CHARACTER_NAME, RACE_MENU, TAB_KEY
from .errors import Inconclusive
from .game import between_visits
from .scenarios.session import guest_picks_character_at_join, join_wait as wait_scenario
from .session import Session

KEPT = dict(kind="kept", key="0000000000000002", name="Rin", level=9)
NEW = dict(kind="new", key="0000000000000000", name="", level=0)


def heartbeat(stage="joined", *, request="current", port=2468, world=47, state="ready", transfer=True, picked=KEPT):
    return dict(player_id=4, player=dict(has_3d=True), line=dict(online=True), menus=["HUD Menu"],
                session=dict(request=request, port=port, state=state, world=world, active=True,
                             world_ready=True, transfer=transfer),
                game=dict(join=dict(state=stage, joining=stage != "joined", picked=picked)))


def cancelled_join():
    status = heartbeat("idle", state="failed", world=0, transfer=False)
    status.update(player_id=0, line=dict(online=False))
    status["session"].update(active=False, error="join cancelled or refused")
    status["game"]["join"].update(visible=False)
    return status


SOLO = dict(name="Ana", level=9, gold=37, worn=2, favorites=0, globals=3, race=1, base="own", base_bytes=40,
            skills="own", perks=[], spells=[], installed=False)


class JoinWait(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = Mock(failure=AssertionError, cleanup_errors=[])
        ctx.wait_for.side_effect = JoinWorld.observe
        ctx.session_port.return_value = 2468
        ctx.talking_to.return_value = True
        self.prompt = dict(shown=True, text="Waiting for the host&#39;s game to save. Press Esc to cancel.")
        ctx.ui_element.side_effect = [dict(shown=True, text="1. Ana"), self.prompt, self.prompt]
        self.offer = dict(heartbeat(), game=dict(join=dict(state="choosing_character", visible=True, characters=[
            dict(kind="bring", name="Ana", key="0000000000000001")])))
        self.waiting = dict(heartbeat(), game=dict(join=dict(state="receiving_world", visible=True)))
        ctx.guest.read_status.side_effect = [self.offer, self.waiting, self.waiting, self.waiting]
        ctx.game.return_value.rpc.return_value = dict(cancelled_join(), ok=True)
        ctx.menus.return_value = {"TweenMenu"}
        self.after = SOLO
        self.sheets = 0
        ctx.player_command.side_effect = self.answer
        for target, name in ((join_wait.population, "fresh"), (join_wait.visit_exit, "finishes_startup")):
            patched = patch.object(target, name)
            patched.start()
            self.addCleanup(patched.stop)

    def answer(self, who, request):
        if request["cmd"] != "character":
            return dict(request="current")
        self.sheets += 1
        return SOLO if self.sheets == 1 else self.after

    def keys(self):
        return self.ctx.tap_key.call_args_list

    def test_tab_waits_escape_cancels_and_tab_then_opens_the_own_menu(self):
        wait_scenario.run(self.ctx)
        self.assertEqual(self.keys(), [call("client", 2), call("guest", TAB_KEY), call("guest", ESCAPE_KEY),
                                       call("guest", TAB_KEY)])
        self.ctx.leave_dialogue.assert_called_once_with("host")

    def test_a_menu_opened_by_tab_or_an_ended_conversation_fails_before_the_cancel(self):
        for menus, talking, error in ((["HUD Menu", "TweenMenu"], True, "Tab opened"), (["HUD Menu"], False, "talking")):
            self.setUp()
            self.ctx.guest.read_status.side_effect = [self.offer, self.waiting, self.waiting, dict(self.waiting, menus=menus)]
            self.ctx.talking_to.side_effect = [True, talking]
            with self.subTest(error=error), self.assertRaisesRegex(AssertionError, error):
                wait_scenario.run(self.ctx)
            self.assertNotIn(call("guest", ESCAPE_KEY), self.keys())
            self.ctx.leave_dialogue.assert_called_once_with("host")

    def test_a_cancel_that_changes_the_solo_character_fails(self):
        self.after = dict(SOLO, gold=0, skills="host")
        with self.assertRaisesRegex(AssertionError, "gold.*skills"):
            wait_scenario.run(self.ctx)

    def test_without_a_visible_prompt_no_key_is_pressed(self):
        self.ctx.ui_element.side_effect = [dict(shown=True, text="1. Ana")] + [None] * 16
        self.ctx.guest.read_status.side_effect = [self.offer] + [self.waiting] * 17
        with self.assertRaisesRegex(AssertionError, "visible cancel prompt"):
            wait_scenario.run(self.ctx)
        self.assertEqual(len(self.keys()), 1)


class CharacterPicks(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = Mock(failure=AssertionError, cleanup_errors=[])
        ctx.wait_for.side_effect = JoinWorld.observe
        self.first = dict(key=KEPT["key"], name="Rin", level=9)
        self.own = dict(key="0000000000000009", name="Prisoner", level=3)
        self.rinara = dict(key="000000000000000a", name=NEW_CHARACTER_NAME, level=1)
        self.plays = self.first
        ctx.player_record.side_effect = lambda who: self.own if who == "" else self.plays
        ctx.kept_records.return_value = {KEPT["key"]: self.first}
        ctx.guest.read_status.return_value = dict(heartbeat(), player_id=0, line=dict(online=False),
                                                  session=dict(active=False, world_ready=True))
        ctx.console_on.side_effect = self.load
        ctx.joins_picking.side_effect = self.pick
        self.shown = {}

    def load(self, who, command):
        self.plays = self.own

    def pick(self, what, kind, **row):
        self.plays = self.first if kind == "kept" else self.own
        offer = dict(kind=kind, key=self.plays["key"], name=self.plays["name"], level=self.plays["level"])
        return [dict(offer, **self.shown.get(kind, {})), NEW]

    def creates(self, ctx):
        self.plays = self.rinara
        return dict(name=NEW_CHARACTER_NAME)

    def play(self):
        self.plays = self.first
        with patch.object(character_picks, "native_save") as files, \
                patch.object(character_picks, "joins_as_new_character", side_effect=self.creates), \
                patch.object(character_picks, "expect_entered_as_made") as entered, \
                patch.object(character_picks, "poses_end_as_hosts") as poses:
            files.save_path.return_value.stem = "Save900"
            guest_picks_character_at_join.run(self.ctx)
            entered.assert_called_once_with(self.ctx, dict(name=NEW_CHARACTER_NAME))
            poses.assert_called_once_with(self.ctx)

    def test_each_pick_enters_as_itself_and_the_first_comes_back_by_id(self):
        self.play()
        ctx = self.ctx
        self.assertEqual([(c.args[1], c.kwargs) for c in ctx.joins_picking.call_args_list], [
            ("kept", dict(name="Rin", key=KEPT["key"])), ("bring", dict(name="Prisoner")),
            ("kept", dict(name="Rin", key=KEPT["key"]))])
        self.assertEqual([c.kwargs["key"] for c in ctx.expect_plays.call_args_list],
                         [KEPT["key"], self.own["key"], self.rinara["key"], KEPT["key"]])
        self.assertEqual(ctx.guest_leaves_to_main_menu.call_count, 4)

    def test_a_panel_level_unlike_the_character_that_enters_fails(self):
        for kind in ("kept", "bring"):
            self.shown = {kind: dict(level=44)}
            with self.subTest(kind=kind), self.assertRaisesRegex(AssertionError, "the panel showed.*level"):
                self.play()
        self.shown = dict(kept=dict(level=None))
        with self.assertRaisesRegex(Inconclusive, "level"):
            self.play()

    def test_the_second_character_needs_an_id_the_host_had_not_kept(self):
        self.own["key"] = KEPT["key"]
        with self.assertRaisesRegex(AssertionError, "id of its own.*reused"):
            self.play()
        self.assertTrue(joins.new_key("", []))


class JoinWorld(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = Mock()
        ctx.failure = AssertionError
        ctx.wait_for.side_effect = self.observe
        ctx.host.read_status.return_value = dict(heartbeat("hosting", transfer=False), player_id=1)
        ctx.session_port.side_effect = lambda: JoinActions.session_port(ctx)
        ctx.finishes_join.side_effect = lambda *a, **kw: JoinActions.finishes_join(ctx, *a, **kw)
        ctx.world_sync_problems.return_value = []
        ctx.menus.return_value = {"HUD Menu"}
        ctx.player_record.return_value = dict(key=KEPT["key"], name="Rin")
        ctx.both_see_each_other.return_value = {"host": {21: [1, 2, 3]}, "client": {22: [4, 5, 6]}}
        ctx.player_command.return_value = dict(ok=True, request="current")
        self.menu = dict(menus=["Main Menu"], player_id=0, line=dict(online=False),
                         session=dict(active=False, world_ready=False))
        self.solo = dict(self.menu, menus=["HUD Menu"], player=dict(has_3d=True),
                         session=dict(active=False, world_ready=True))

    @staticmethod
    def observe(label, predicate, timeout, **kwargs):
        for _ in range(16):
            if result := predicate():
                return result
        raise AssertionError(label)

    def test_late_duo_loads_only_the_host_and_joins_the_same_guest_from_the_menu(self):
        ctx = self.ctx
        ctx.game.side_effect = lambda who=None: Session.game(ctx, who)
        ctx.start_session.return_value = dict(port=2468)
        ctx.joins_with_world.side_effect = lambda *a, **kw: JoinActions.joins_with_world(ctx, *a, **kw)
        ctx.guest.read_status.return_value = heartbeat()
        ctx.player_copy.return_value = 22
        args = argparse.Namespace(save="LateDragonRising", cell=None, main_menu=False, level=None, seconds=30,
                                  npc=None, keep_running=False)
        Session.command_duo(ctx, args)
        host, guest = ctx.start_launch.call_args_list
        self.assertIs(host.kwargs["_game"], ctx.game("host"))
        self.assertEqual(host.args[0].save, args.save)
        self.assertFalse(host.args[0].main_menu)
        self.assertIs(guest.kwargs["_game"], ctx.game("guest"))
        self.assertTrue(guest.args[0].main_menu)
        ctx.start_session.assert_called_once_with("", _game=ctx.host)
        ctx.player_command.assert_called_once_with("client", {"cmd": "join_world", "port": 2468})
        ctx.place_before.assert_called_once_with("client", 22, 100)

    def test_qasmoke_duo_keeps_the_file_session_commands_for_both_loaded_games(self):
        ctx = self.ctx
        ctx.game.side_effect = lambda who=None: Session.game(ctx, who)
        ctx.local_player.return_value = dict(position=[0, 1, 2])
        ctx.start_session.return_value = dict(port=2468)
        args = argparse.Namespace(save=None, cell="QASmoke", main_menu=False, level=None, seconds=30,
                                  npc=None, keep_running=False)
        Session.command_duo(ctx, args)
        self.assertEqual([c.args[0] for c in ctx.start_launch.call_args_list], [args, args])
        self.assertEqual(ctx.start_session.call_args_list, [
            call("", _game=ctx.host), call("join 2468", _game=ctx.guest)])
        ctx.joins_with_world.assert_not_called()
        ctx.player_command.assert_not_called()

    def test_only_this_request_installed_in_the_current_host_world_completes_a_rejoin(self):
        ctx = self.ctx
        samples = [None, heartbeat(request="old"), heartbeat("refused", port=2467),
                   heartbeat("receiving_world", state="joining", transfer=False), heartbeat("loading"),
                   heartbeat(transfer=False), heartbeat(world=0), heartbeat(world=48),
                   dict(heartbeat(), player_id=1), dict(heartbeat(), player=None),
                   dict(heartbeat(), game={"join": {"state": "joined"}}),
                   dict(heartbeat(), menus=["HUD Menu", "Fader Menu"]), heartbeat()]
        ctx.guest.read_status.side_effect = samples
        JoinActions.joins_with_world(ctx, "rejoin", make_character=True)
        self.assertEqual(ctx.guest.read_status.call_count, len(samples))
        ctx.player_command.assert_called_once_with("client", {"cmd": "join_world", "port": 2468})
        ctx.finishes_race_menu.assert_not_called()
        ctx.player_record.assert_called_once_with("client")
        ctx.both_see_each_other.assert_called_once_with()
        ctx.world_sync_problems.assert_called_once_with()
        ctx.apply_pack_world_memcap.assert_called_once_with(_game=ctx.guest)

    def test_new_late_save_guest_names_once_and_follows_the_original_admission(self):
        ctx = self.ctx
        creating = dict(heartbeat("creating_character", state="creating", transfer=False, picked=NEW), menus=[RACE_MENU])
        ctx.guest.read_status.side_effect = [dict(creating, menus=["Loading Menu"]), creating, creating, creating,
                                             creating, heartbeat("receiving_world", state="joining"), heartbeat(picked=NEW)]
        ctx.race_panel.side_effect = [-1, 0, 0]
        ctx.menu_var.side_effect = [True, 0]
        ctx.player_record.return_value = dict(key="0000000000000003", name="Courier")
        JoinActions.joins_with_world(ctx, "late save", make_character=True)
        self.assertEqual(ctx.race_panel.call_count, 3)
        ctx.finishes_race_menu.assert_called_once_with("late save and names a new character", "Courier")
        ctx.player_command.assert_called_once_with("client", {"cmd": "join_world", "port": 2468})
        ctx.player_record.assert_called_once_with("client")

    def test_wrong_character_after_naming_is_a_failed_join(self):
        ctx = self.ctx
        ctx.guest.read_status.side_effect = [
            dict(heartbeat("creating_character", state="creating", picked=NEW), menus=[RACE_MENU]), heartbeat(picked=NEW)]
        ctx.race_panel.return_value = 0
        ctx.menu_var.return_value = False
        ctx.player_record.return_value = dict(key="0000000000000003", name="Prisoner")
        with self.assertRaisesRegex(AssertionError, "Prisoner"):
            JoinActions.joins_with_world(ctx, "late save", make_character=True)

    def test_cancel_requires_a_closed_panel_and_an_offline_player_on_the_same_attempt(self):
        status = cancelled_join()
        self.assertEqual(visits.cancellation_problems(status, "current"), [])
        for changed, request in ((status, "earlier"), (dict(status, player_id=4), "current"),
                                 (dict(status, menus=["Loading Menu"]), "current"),
                                 (dict(status, game=dict(join=dict(visible=True))), "current"),
                                 (dict(status, session=dict(status["session"], error="timed out")), "current")):
            self.assertTrue(visits.cancellation_problems(changed, request))

    def test_join_cancel_observes_the_rendered_save_wait_not_the_earlier_acknowledgement(self):
        row = dict(join=dict(state="receiving_world", visible=True),
                   prompt=dict(shown=True, text="Waiting for the host's game to save. Press Esc to cancel."))
        self.assertEqual(visits.prompt_problems(row), [])
        for part, change in (("join", dict(visible=False)), ("join", dict(state="loading")),
                             ("prompt", dict(shown=False)),
                             ("prompt", dict(text="Waiting for the host to accept your character...")),
                             ("prompt", dict(text="Waiting for the host's game to save."))):
            with self.subTest(change=change):
                self.assertTrue(visits.prompt_problems(dict(row, **{part: row[part] | change})))
        with self.assertRaises(Missing):
            visits.prompt_problems(dict(row, prompt=None))

    def test_duplicate_names_pick_by_key_only_after_the_correct_row_is_visible(self):
        ctx = self.ctx
        rows = [dict(KEPT, key="0000000000000001"), KEPT]
        panel = dict(heartbeat("choosing_character", state="joining", transfer=False),
                     game={"join": dict(state="choosing_character", visible=True, characters=rows)})
        ctx.guest.read_status.side_effect = [self.menu, panel, panel, panel, None, heartbeat("loading"), heartbeat()]
        ctx.ui_element.side_effect = [dict(shown=False), dict(shown=True, text="Other"), dict(shown=True, text="Rin")]
        self.assertEqual(JoinActions.joins_picking(ctx, "pick", "kept", key=KEPT["key"]), rows)
        ctx.player_command.assert_called_once_with("client", {"cmd": "join_world", "port": 2468, "choose": True})
        self.assertEqual(ctx.ui_element.call_args_list, [call("client", "pick-1")] * 3)
        ctx.tap_key.assert_called_once_with("client", 0x03)

    def test_new_character_uses_the_last_row_without_forgetting_existing_characters(self):
        ctx = self.ctx
        rows = [dict(KEPT, key=f"{i:016x}", name=NEW_CHARACTER_NAME) for i in range(1, 11)] + [NEW]
        panel = dict(heartbeat("choosing_character", state="joining", transfer=False),
                     game={"join": dict(state="choosing_character", visible=True, characters=rows)})
        creating = dict(heartbeat("creating_character", state="creating", picked=NEW), menus=[RACE_MENU])
        ctx.guest.read_status.side_effect = [panel, panel, creating, creating, heartbeat(picked=NEW)]
        ctx.ui_element.return_value = dict(shown=True, text="New character")
        ctx.session_ui.side_effect = [dict(selected="pick-1"), dict(selected="pick-9"), dict(selected="pick-10")]
        ctx.race_panel.return_value = 0
        ctx.menu_var.return_value = False
        ctx.player_record.return_value = dict(key="000000000000000b", name=NEW_CHARACTER_NAME)
        appearance = ({"name": NEW_CHARACTER_NAME}, {16: "00"}, [{"color": 3}])
        ctx.makes_new_character.return_value = appearance
        self.assertEqual(JoinActions.joins_creating(ctx, "create"), appearance)
        ctx.player_command.assert_called_once_with("client", {"cmd": "join_world", "port": 2468, "choose": True})
        ctx.ui_element.assert_called_once_with("client", "pick-10")
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", 0xD0)] * 9 + [call("client", ENTER_KEY)])
        ctx.makes_new_character.assert_called_once_with()
        ctx.finishes_race_menu.assert_not_called()

    def test_new_character_must_receive_an_id_absent_from_the_picker(self):
        ctx = self.ctx
        panel = dict(heartbeat(), game={"join": dict(state="choosing_character", visible=True, characters=[KEPT, NEW])})
        creating = dict(heartbeat("creating_character", state="creating", picked=NEW), menus=[RACE_MENU])
        ctx.guest.read_status.side_effect = [panel, creating, creating, heartbeat(picked=NEW)]
        ctx.ui_element.return_value = dict(shown=True, text="New character")
        ctx.race_panel.return_value = 0
        ctx.menu_var.return_value = False
        ctx.player_record.return_value = dict(key=KEPT["key"], name=NEW_CHARACTER_NAME)
        with self.assertRaisesRegex(AssertionError, "reused an offered key"):
            JoinActions.joins_creating(ctx, "create")

    def test_ambiguous_kept_names_do_not_pick_the_first_character(self):
        ctx = self.ctx
        rows = [KEPT, dict(KEPT, key="0000000000000003")]
        ctx.guest.read_status.return_value = dict(heartbeat(), game={"join": dict(
            state="choosing_character", visible=True, characters=rows)})
        with self.assertRaisesRegex(AssertionError, "needs one kept row"):
            JoinActions.joins_picking(ctx, "rejoin", "kept", name="Rin")
        ctx.tap_key.assert_not_called()

    def test_automatic_join_needs_the_picked_key_even_when_the_installed_name_matches(self):
        ctx = self.ctx
        for picked in (None, dict(KEPT, key="0000000000000001"), NEW):
            with self.subTest(picked=picked), self.assertRaisesRegex(AssertionError, "row"):
                ctx.guest.read_status.return_value = heartbeat(picked=picked)
                JoinActions.joins_with_world(ctx, "join")
        ctx.both_see_each_other.assert_not_called()

    def test_an_expected_row_checks_the_default_without_steering_it(self):
        ctx = self.ctx
        ctx.guest.read_status.return_value = heartbeat(picked=dict(KEPT, kind="mine"))
        with self.assertRaisesRegex(AssertionError, "accepted.*mine.*selected.*kept"):
            JoinActions.joins_with_world(ctx, "rejoin", expected=KEPT)
        ctx.player_command.assert_called_once_with("client", {"cmd": "join_world", "port": 2468})
        ctx.tap_key.assert_not_called()

    def test_same_key_in_two_sources_does_not_allow_a_different_pick(self):
        ctx = self.ctx
        brought, portable = dict(KEPT, kind="bring"), dict(KEPT, kind="mine")
        panel = dict(heartbeat("choosing_character", state="joining", transfer=False),
                     game={"join": dict(state="choosing_character", visible=True, characters=[portable, brought])})
        ctx.guest.read_status.side_effect = [panel, heartbeat("receiving_world"), heartbeat(picked=portable)]
        ctx.ui_element.return_value = dict(shown=True, text="Rin")
        with self.assertRaisesRegex(AssertionError, "accepted.*mine.*selected.*bring"):
            JoinActions.joins_picking(ctx, "use the loaded version", "bring", key=brought["key"])
        ctx.tap_key.assert_called_once_with("client", 0x03)
        ctx.both_see_each_other.assert_not_called()

    def test_a_refusal_an_ended_visit_and_cancellation_stop_the_wait(self):
        ctx = self.ctx
        for stage in ("refused", "ended"):
            guest = heartbeat(stage, state="failed")
            guest["game"]["join"].update(reason="mods_differ", message="Mismatch", details=["extra Other.esp"])
            ctx.guest.read_status.return_value = guest
            with self.assertRaisesRegex(AssertionError, "mods_differ.*extra Other.esp"):
                JoinActions.joins_with_world(ctx, "join")
        ctx.guest.read_status.return_value = heartbeat("idle", state="disconnected")
        with self.assertRaisesRegex(AssertionError, "disconnected"):
            JoinActions.joins_with_world(ctx, "join")
        ctx.both_see_each_other.assert_not_called()

    def test_missing_receipt_and_an_unready_host_do_not_start_the_wait(self):
        ctx = self.ctx
        ctx.player_command.return_value = dict(ok=True)
        with self.assertRaisesRegex(AssertionError, "request id"):
            JoinActions.joins_with_world(ctx, "join")
        ctx.host.read_status.return_value = heartbeat()
        with self.assertRaisesRegex(AssertionError, "no ready local session"):
            JoinActions.joins_with_world(ctx, "join")
        ctx.guest.read_status.assert_not_called()

    def test_an_offline_transport_still_waits_for_the_solo_game(self):
        ctx = self.ctx
        leaving = dict(self.solo, session=dict(active=True, world_ready=True))
        loading = dict(self.solo, menus=["Loading Menu"])
        self.assertFalse(between_visits(dict(self.menu, session=dict(world_ready=False))))
        ctx.guest.read_status.side_effect = [leaving, loading, self.solo]
        ActorsActions.disconnect_client(ctx)
        self.assertEqual(ctx.guest.read_status.call_count, 3)
        ctx.quit_to_main_menu.assert_not_called()

    def test_rejoin_uses_the_return_destination_instead_of_the_old_session(self):
        ctx = self.ctx
        ctx.game_state.return_value = {"online": False}
        ctx.guest.read_status.side_effect = [dict(self.menu, menus=["Loading Menu"]), self.menu, self.solo]
        SessionActions.rejoin_client(ctx)
        ctx.joins_with_world.assert_called_once_with("rejoins from the main menu")
        ctx.start_session.assert_not_called()
        SessionActions.rejoin_client(ctx)
        ctx.start_session.assert_called_once_with("join 2468", _game=ctx.guest)

    def test_only_a_restored_solo_game_needs_system_quit_to_reach_the_menu(self):
        ctx = self.ctx
        ctx.takes_input.return_value = True
        ctx.game_state.return_value = dict(hosting=True, players=[])
        ctx.guest.read_status.side_effect = [self.menu, self.solo, self.menu]
        SessionActions.guest_leaves_to_main_menu(ctx)
        ctx.quit_to_main_menu.assert_not_called()
        SessionActions.guest_leaves_to_main_menu(ctx)
        ctx.quit_to_main_menu.assert_called_once_with("client")
        self.assertEqual(ctx.player_command.call_args_list, [call("client", {"cmd": "leave_session"})] * 2)
