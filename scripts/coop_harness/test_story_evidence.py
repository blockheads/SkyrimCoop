"""Offline replay of the story, journal, scripted effects and reward checkpoints."""
import json
import unittest
from unittest.mock import Mock, call, patch

from .actions.story import StoryActions
from .checks import Missing, quests, rewards, story
from .common import ALL_CONTROLS, CREATED_ID, DOWN_KEY, FADE_TO_BLACK_IMOD, LUTE_QUEST, STORY_NODE_PASSED
from .errors import Inconclusive, TestFailure as Failure
from .registrations import register_flows
from .registry import Registry
from .scenarios import native_quests, personal_scripts
from .scenarios import rewards as turn_in
from .scenarios import story as scenes
from .test_live_oracles import wait


def journal(stage=20, **changes):
    return dict(flags=1, stage=stage, done=[stage], objectives=[[stage, 1]], listed=1, roles=[[3, False, 99]],
                history=[[stage, 0]], snapshot_pages=1, fragments=0, stages=0, skipped=0) | changes


class Journals(unittest.TestCase):
    def test_loaded_journal_follows_quiet_admission_guest_attempt_completion_reset_and_radiant_roles(self):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.game.return_value.read_status.return_value = dict(session=dict(world_ready=True))
        before = dict(host=journal(15, stages=1, fragments=1), guest=journal(0))
        ready = dict(host=journal(15), guest=journal(15))
        displayed = dict(host=journal(stages=2), guest=journal(stages=2, skipped=2))
        completed = dict(host=journal(flags=2), guest=journal(flags=2))
        stopped = dict(host=journal(0, flags=0), guest=journal(0, flags=0))
        radiant = dict(host=journal(), guest=journal(native_roles=[], marker_reads=[]))
        rows = [{}, before, ready, {}, ready, displayed, completed, stopped, stopped, {}, radiant, stopped, {}]
        with (patch.object(native_quests, "read", side_effect=rows) as read,
              patch.object(native_quests, "journal_size") as census,
              patch.object(native_quests.population, "fresh"), patch.object(native_quests.pickup, "connect")):
            native_quests.run(ctx)
        census.assert_called_once_with(ctx)
        self.assertEqual(read.call_count, len(rows))
        self.assertEqual(ctx.console_on.call_args_list[2:5], [
            call("guest", "setstage BardsCollegeLute 20"), call("host", "setstage BardsCollegeLute 20"),
            call("host", "completequest BardsCollegeLute")])
        self.assertEqual(ctx.cleanup_errors, [])

    def test_admission_needs_snapshot_and_never_dispatches_a_guest_stage_or_fragment(self):
        host = journal(15, stages=1)
        self.assertFalse(quests.before_admission(dict(host=host, guest=journal(0))))
        rows = dict(host=host, guest=journal(15))
        self.assertFalse(quests.admitted(rows))
        wrong = dict(host=dict(host, snapshot_pages=0), guest=journal(15, fragments=1, stages=1))
        self.assertEqual(len(quests.admitted(wrong)), 3)
        self.assertTrue(quests.guest_attempt(dict(rows, guest=journal(15, done=[15, 20]))))

    def test_displayed_checks_skipped_stages_history_roles_and_fragments_together(self):
        host = journal(stages=2)
        guest = journal(stages=2, skipped=2)
        self.assertFalse(quests.displayed(dict(host=host, guest=guest), 1))
        self.assertFalse(quests.displayed(dict(host=dict(host, fragments=1), guest=guest), 0))
        wrong = dict(guest, listed=0, roles=[], history=[], stages=1, skipped=0, fragments=1, objectives=[])
        issues = " ".join(quests.displayed(dict(host=host, guest=wrong), 0))
        for key in ("roles", "history", "stages", "skipped", "fragment", "journal", "objectives"):
            self.assertIn(key, issues)
        for change in (dict(fragments=None), dict(stages=False), dict(roles=[[3, 0, 99]]),
                       dict(history=[[]]), dict(objectives=[[20, True]])):
            with self.subTest(change=change), self.assertRaises(Missing):
                quests.displayed(dict(host=host, guest=guest | change), 1)

    def test_completion_reset_and_radiant_roles_have_distinct_requirements(self):
        closed = journal(flags=2)
        self.assertFalse(quests.completed(dict(host=closed, guest=closed)))
        self.assertTrue(quests.reset(dict(host=closed, guest=closed)))
        reset = journal(0, flags=0, done=[])
        self.assertFalse(quests.reset(dict(host=reset, guest=reset)))
        self.assertFalse(quests.stopped(dict(host=reset, guest=reset)))
        self.assertTrue(quests.stopped(dict(host=journal(flags=0x80), guest=journal(flags=0x80))))
        self.assertFalse(quests.radiant(dict(host=journal(), guest=journal())))
        for roles in ([], [[0, False, 0x14]], [[3, True, 7]]):
            self.assertTrue(quests.radiant(dict(host=journal(roles=roles), guest=journal(roles=roles))))

    def test_gate_keeps_both_stages_guest_objective_and_both_fragment_counts(self):
        registry = Registry()
        register_flows(registry)
        flow = registry["quest-stage-reaches-guest"]
        self.assertIn("gate", flow.tags)
        for objective, host, guest, issues in ((1, 2, 0, 0), (0, 0, 2, 3)):
            ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
            ctx.quest_snapshot.side_effect = [dict(done=[15]), dict(done=[15, 20])]
            ctx.client_quest_matches.side_effect = [
                {}, dict(guest=dict(done=[15])), dict(guest=dict(done=[15, 20], objectives={20: objective})), {}]
            ctx.quest_fragments.side_effect = [host, guest]
            if issues:
                with self.assertRaisesRegex(Failure, "guest fragments.*host ran no.*objective 20"):
                    flow.run(ctx)
                self.assertEqual(len(ctx.observe.call_args.kwargs["differences"]), issues)
            else:
                flow.run(ctx)
            self.assertEqual(ctx.console_on.call_args_list, [
                call("", "resetquest BardsCollegeLute"), call("", "setstage BardsCollegeLute 15"),
                call("", "setstage BardsCollegeLute 20"), call("", "resetquest BardsCollegeLute")])
            self.assertEqual(ctx.quest_fragments.call_count, 2)
            self.assertEqual(ctx.cleanup_errors, [])

    def test_equal_reset_journals_do_not_prove_the_earlier_host_stage_reached_the_guest(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.quest_snapshot.return_value = dict(done=[15])
        ctx.client_quest_matches.return_value = dict(host=dict(done=[]), guest=dict(done=[]))
        with self.assertRaisesRegex(Failure, "retain stage 15"):
            scenes.lute_stage(ctx, 15)
        ctx.quest_snapshot.assert_called_once_with("", LUTE_QUEST)
        ctx.client_quest_matches.assert_called_once()

    def test_created_alias_uses_base_and_compares_locations_and_objectives(self):
        ctx = Mock()
        raw = dict(stage=15, done=[15], objectives={15: 1}, flags=1, aliases={3: (CREATED_ID + 8, "npc")},
                   bases={3: 78}, locations={2: 61})
        ctx.quest_snapshot.side_effect = [raw, dict(raw, flags=5, aliases={3: (CREATED_ID + 2, "")}),
                                          dict(raw, bases={3: 0})]
        host = StoryActions.synced_quest(ctx, "", 42)
        guest = StoryActions.synced_quest(ctx, "client", 42)
        self.assertFalse(quests.journal_problems(dict(host=host, guest=guest), synced=True))
        changed = dict(guest, objectives={}, locations={}, aliases={3: ("created", 77)})
        replayed = json.loads(json.dumps(dict(host=host, guest=changed)))
        self.assertEqual(len(quests.journal_problems(replayed, synced=True)), 3)
        with self.assertRaises(Inconclusive):
            StoryActions.synced_quest(ctx, "", 42)

    def test_unreadable_objectives_cannot_hide_a_wrong_stage_or_role(self):
        host = dict(stage=20, done=[15], flags=1, objectives=[], roles=[], history=[])
        guest = dict(host, objectives=None)
        with self.assertRaises(Missing):
            quests.journal_problems(dict(host=host, guest=guest))
        guest.update(stage=15, roles=[[1, False, 34]])
        issues = quests.journal_problems(dict(host=host, guest=guest))
        self.assertEqual([issue.split()[0] for issue in issues[:2]], ["stage", "roles"])
        self.assertIn("objectives", issues[-1])

    def test_quest_timeout_uses_exactly_one_pair_per_poll(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        row = dict(stage=15, done=[15], flags=1, objectives={}, aliases={}, locations={})
        ctx.synced_quest.side_effect = [row, dict(row, stage=20, done=[15, 20])] * 3
        with self.assertRaisesRegex(Failure, "stage host 20.*done host"):
            StoryActions.client_quest_matches(ctx, LUTE_QUEST, "mismatch")
        self.assertEqual(ctx.synced_quest.call_count, 6)
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["guest"], row)
        self.assertEqual(len(ctx.observe.call_args.kwargs["differences"]), 2)

    def test_missing_fragment_counter_cannot_prove_a_quiet_guest(self):
        ctx = Mock()
        for count in (None, False, -1):
            ctx.player_command.return_value = {"runs": count}
            with self.assertRaisesRegex(Inconclusive, "fragment count"):
                StoryActions.quest_fragments(ctx, "client", 1)
        ctx.player_command.return_value = {"runs": 0}
        self.assertEqual(StoryActions.quest_fragments(ctx, "client", 1), 0)

    def test_demote_rpc_success_alone_does_not_prove_release(self):
        ctx = Mock(failure=Failure, cleanup_errors=[])
        ctx.in_memory.return_value = False
        ctx.game.return_value.rpc.return_value = dict(ok=True)
        ctx.player_command.return_value = dict(ok=True, let_go=False)
        with self.assertRaisesRegex(Failure, "let_go"):
            scenes.scenario_stale_alias_reference_loads(ctx)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 1)
        ctx.console_on.assert_called_with("", "stopquest CR03")
        self.assertFalse(quests.filled({"aliases": {7: [99, ""]}}, 7, 99))
        self.assertTrue(quests.filled({"aliases": {}}, 7, 99))

    def test_one_bad_death_script_frame_is_decisive(self):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.spawn_host_npc.return_value = (123, None, 456)
        ctx.actors_on.return_value = {"456": {"dead": True}}
        ctx.stage_script_state.side_effect = ["waiting", "waiting", "inactive", "inactive", "waiting"]
        with self.assertRaisesRegex(Failure, "inactive"):
            scenes.scenario_death_stage_runs_once(ctx)
        self.assertEqual(ctx.stage_script_state.call_count, 4)
        self.assertTrue(story.death_window(dict(state="waiting", elapsed=2.99)))
        self.assertFalse(story.death_window(dict(state="waiting", elapsed=3)))

    def test_wrong_attacker_cannot_be_hidden_by_the_trial_pass_stage(self):
        self.assertFalse(quests.trial(dict(done=[10])))
        self.assertTrue(quests.trial(dict(done=[10]), passed=True))
        self.assertFalse(quests.trial(dict(done=[10, 150]), passed=True))
        self.assertTrue(quests.trial(dict(done=[10, 110, 150]), passed=True))

    def test_failed_arm_still_stops_both_quest_probes(self):
        ctx = Mock(failure=Failure, cleanup_errors=[])
        ctx.player_command.side_effect = [{}, Failure("guest arm"), Failure("host stop"), {}]
        with patch.object(native_quests.population, "fresh"), self.assertRaisesRegex(Failure, "guest arm"):
            native_quests.run(ctx)
        self.assertEqual(ctx.player_command.call_args_list[-2:], [
            call(who, dict(cmd="quest_status", quest=LUTE_QUEST, stop=True)) for who in ("host", "guest")])
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["host stop"])
        ctx.console_on.assert_not_called()

    def test_gift_list_distinguishes_closed_empty_and_unreadable_from_stock(self):
        menus = ["GiftMenu"]
        self.assertTrue(quests.gift_entries(dict(menus=[])))
        self.assertTrue(quests.gift_entries(dict(menus=menus, entries=[])))
        with self.assertRaises(Missing):
            quests.gift_entries(dict(menus=menus, entries=[None]))
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.game.return_value.read_status.side_effect = [dict(menus=m) for m in ([], menus, [])]
        ctx.menu_var.side_effect = [1.0, "Potion"]
        native_quests.gift_list(ctx)
        self.assertEqual(ctx.game.return_value.read_status.call_count, 3)
        self.assertEqual(ctx.menu_var.call_count, 2)

    def test_gift_outcomes_require_the_actual_transfer_and_both_histories(self):
        row = dict(host=journal(), guest=journal(), recorded=1, counts=[3, 1])
        self.assertFalse(quests.transfer(row, (3, 2)))
        bad = dict(row, host=journal(10), guest=journal(10, fragments=1), counts=[2, 2])
        self.assertEqual(len(quests.transfer(bad, (3, 2))), 6)
        with self.assertRaisesRegex(Missing, "record"):
            quests.transfer(dict(row, recorded=None), (3, 2))
        interrupted = dict(row, host=journal(10), guest=journal(10))
        self.assertFalse(quests.interrupted(interrupted, (3, 1)))
        self.assertTrue(quests.interrupted(row, (3, 2)))

    def test_empty_alvor_stock_is_valid_but_a_missing_copy_read_is_not(self):
        row = dict(host=journal(47), guest=journal(47), recorded=1, copied=0, counts=[3, 1, 0])
        self.assertFalse(quests.transfer(row, (3, 0, 1), supplies=True))
        with self.assertRaises(Missing):
            quests.transfer(dict(row, copied=None), (3, 0, 1), supplies=True)
        self.assertTrue(quests.transfer(dict(row, copied=1), (3, 0, 1), supplies=True))

    def test_missing_quest_world_does_not_read_or_retry_an_action(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.game.return_value.read_status.return_value = {"session": {"world_ready": False}}
        with self.assertRaisesRegex(Inconclusive, "host world"):
            native_quests.wait_for(ctx, "journal", LUTE_QUEST, lambda host, guest: True)
        ctx.player_command.assert_not_called()


class StoryManager(unittest.TestCase):
    def test_arrivals_merge_drains_without_reselecting_tickets_or_rereading_order(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.player_command.side_effect = [
            dict(captured=[[3, 5, 7, 42]], outcomes=[]),
            dict(captured=[[3, 5, 9, 20]], outcomes=[]),
            dict(captured=[[5, 6, 11, 42]], outcomes=[[7, STORY_NODE_PASSED, 1]])]
        ctx.story_processing_order.return_value = [(7, True), (9, False)]
        scenes.host_arrivals(ctx, 42, 102)
        ctx.story_processing_order.assert_called_once_with("", {7, 9}, 102)
        self.assertEqual(ctx.player_command.call_count, 3)

    def test_first_and_second_arrival_each_report_their_own_violation(self):
        self.assertEqual(len(story.arrival_order([[3, False], [5, True]])), 2)
        self.assertTrue(story.processed([[3, True], [3, False]], [3, 5]))
        self.assertFalse(story.arrival_order([[3, True], [5, False]]))
        self.assertTrue(story.node_passed(dict(outcomes=[[8, STORY_NODE_PASSED, 1]]), 7, STORY_NODE_PASSED))

    def test_missing_node_probe_differs_from_a_node_that_never_passed(self):
        for outcome, kind in ((None, Inconclusive), ([], Failure)):
            ctx = Mock(wait_for=wait, failure=Failure)
            ctx.player_command.side_effect = [
                dict(captured=[[3, 5, 7, 42], [3, 5, 9, 20]], outcomes=outcome), dict(captured=[], outcomes=outcome)]
            ctx.story_processing_order.return_value = [(7, True), (9, False)]
            with self.assertRaises(kind) as error:
                scenes.host_arrivals(ctx, 42, 1)
            self.assertIs(type(error.exception), kind)

    def test_no_guest_quest_is_a_real_processed_result(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.story_event_outcome.side_effect = [None, False]
        self.assertIs(scenes.processed_event(ctx, "client", 9, 5), False)
        self.assertEqual(ctx.story_event_outcome.call_count, 2)
        ctx.player_command.return_value = dict(events=[], truncated=True)
        with self.assertRaisesRegex(Inconclusive, "incomplete"):
            StoryActions.story_processing_order(ctx, "", {9}, 5)

    def test_one_crafting_list_and_one_press_per_observed_change(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.select_crafting_entry.side_effect = lambda *a, **kw: StoryActions.select_crafting_entry(ctx, *a, **kw)
        ctx.crafting_entries.side_effect = [3.0, 0, False, 1, 0, 0, 1, 2]
        self.assertEqual(StoryActions.select_makeable_crafting_entry(ctx, "client"), 2)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", DOWN_KEY)] * 2)
        self.assertEqual(ctx.crafting_entries.call_args_list.count(call("client", "entryList.length")), 1)
        ctx.crafting_entries.side_effect = [2, "false"]
        with self.assertRaises(Inconclusive):
            StoryActions.select_makeable_crafting_entry(ctx, "client")
        self.assertEqual(ctx.tap_key.call_count, 2)

    def cooking(self):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        body = dict(session_id=2**40, life=3)
        host, guest = Mock(), Mock()
        ctx.game.side_effect = {"": host, "client": guest}.__getitem__
        guest.read_status.return_value = dict(player_id=7, world={"20": dict(mod=body)}, menus=["MessageBoxMenu"])
        host.read_status.return_value = dict(world={"20": {}, "88": dict(player=True, mod=body)})
        ctx.item_count.side_effect = [0, 1, 1]
        ctx.player_command.side_effect = [dict(ok=True), dict(count=0), dict(count=0), dict(count=1)]
        empty = dict(ok=True, on=True, crafts=[], craft_visits=[], processed=[])
        return ctx, host, guest, empty

    def test_cooking_follows_both_tickets_across_drains_and_checks_both_bags(self):
        ctx, host, guest, empty = self.cooking()
        craft = [scenes.COOKING_SPIT, 0, scenes.COOKED_BEEF]
        visit = [19, 7, 2**40, 3]
        host.rpc.side_effect = [empty, dict(empty, crafts=[[19, *craft]], craft_visits=[visit]),
                                dict(empty, crafts=[[19, *craft]], craft_visits=[visit], processed=[[8, True]]),
                                dict(empty, processed=[[19, False]]), dict(empty, on=False)]
        guest.rpc.side_effect = [empty, dict(empty, crafts=[[8, *craft]], processed=[[19, True]]),
                                 dict(empty, processed=[[8, False]]), empty, dict(empty, on=False)]
        scenes.scenario_guest_craft_raises_story(ctx)
        ctx.open_crafting_station.assert_called_once_with("client", scenes.COOKING_SPIT, "cooking spit")
        ctx.select_makeable_crafting_entry.assert_called_once_with("client")
        ctx.presses_box_button.assert_called_once_with("client", scenes.CREATE_YES)
        self.assertEqual(ctx.item_count.call_args_list, [call("client", 20, scenes.COOKED_BEEF)] * 3)
        record = call("host", dict(cmd="guest_item_count", item=scenes.COOKED_BEEF))
        self.assertEqual(ctx.player_command.call_args_list[1:], [record] * 3)
        for game in (host, guest):
            self.assertEqual(game.rpc.call_args_list, [call(dict(cmd="story_trace", on=True)),
                                                       *[call(dict(cmd="story_trace"))] * 3,
                                                       call(dict(cmd="story_trace", on=False))])
        ctx.leave_crafting_station.assert_called_once()
        self.assertFalse(ctx.cleanup_errors)

    def test_cook_setup_needs_the_current_copy_and_cancels_on_a_failed_arm(self):
        ctx, host, guest, empty = self.cooking()
        host.read_status.return_value["world"]["88"]["mod"] = dict(session_id=2**40, life=2)
        with self.assertRaisesRegex(Inconclusive, "life"):
            scenes.scenario_guest_craft_raises_story(ctx)
        ctx.tap_key.assert_not_called()

        ctx, host, guest, empty = self.cooking()
        host.rpc.side_effect = [empty, dict(ok=False, error="host stop")]
        guest.rpc.side_effect = [dict(ok=False, error="guest arm"), dict(empty, on=False)]
        ctx.presses_box_button.side_effect = lambda *_: guest.read_status.return_value.update(menus=["Crafting Menu"])
        with self.assertRaisesRegex(Inconclusive, "guest arm"):
            scenes.scenario_guest_craft_raises_story(ctx)
        ctx.presses_box_button.assert_called_once_with("client", 1)
        for game in (host, guest):
            game.rpc.assert_called_with(dict(cmd="story_trace", on=False))
        ctx.leave_crafting_station.assert_called_once()
        self.assertIn("host stop", str(ctx.cleanup_errors[0]))

    def test_craft_requires_guest_suppression_and_attributed_host_processing(self):
        craft = [scenes.COOKING_SPIT, 10, scenes.COOKED_BEEF]
        host = dict(ok=True, on=True, crafts=[[19, *craft]], craft_visits=[[19, 7, 81, 3]], processed=[[19, True]])
        guest = dict(ok=True, on=True, crafts=[[8, *craft]], craft_visits=[], processed=[[8, False]])
        cook = dict(player=7, actor=81, life=3)
        self.assertEqual(story.craft_result(dict(guest=guest, host=host), cook, craft[0], craft[2]), ([], []))
        for h, g, verdict, detail in (
                (host, dict(guest, processed=[[8, True]]), Failure, "guest.*started"),
                (host, dict(guest, craft_visits=[[8, 0, 0, 0]]), Failure, "guest.*visited"),
                (dict(host, craft_visits=[]), guest, Failure, "host.*visit"),
                (dict(host, craft_visits=[[19, 1, 81, 3]]), guest, Failure, "player"),
                (dict(host, craft_visits=[[19, 7, 82, 3], [19, 7, 81, 3]]), guest, Failure, "actor"),
                (dict(host, craft_visits=[[19, 7, 81, 2]]), guest, Failure, "life"),
                (dict(host, crafts=[[19, 42, 10, 99]]), guest, Failure, "workbench.*item"),
                (dict(host, crafts=[[19, *craft], [20, *craft]]), guest, Failure, "tickets"),
                (dict(host, crafts=[]), guest, Failure, "host.*no CRFT"),
                (dict(host, processed=[[8, False]]), guest, Failure, "19.*pending"),
                (host, dict(guest, processed=[]), Failure, "8.*pending"),
                (host, dict(guest, processed=[[8, 0]]), Inconclusive, "processed"),
                (dict(host, crafts=None), guest, Inconclusive, "workbench"),
                (dict(host, craft_visits=None), guest, Inconclusive, "craft_visits"),
                (dict(host, on=False), dict(guest, processed=[[8, True]]), Failure, "guest.*started"),
                (dict(ok=False, error="overflow"), guest, Inconclusive, "overflow")):
            ctx = Mock(wait_for=wait, failure=Failure)
            ctx.game.side_effect = {key: Mock(rpc=Mock(return_value=reply))
                                    for key, reply in (("", h), ("client", g))}.__getitem__
            with self.subTest(detail=detail), self.assertRaisesRegex(verdict, detail) as error:
                scenes.craft_ticket(ctx, cook)
            self.assertIs(type(error.exception), verdict)

    def test_souls_require_all_art_a_directed_guest_stream_and_exact_final_gains(self):
        before = dict(host=2, guest=0)
        row = dict(art=dict(host=[[15, 20, 43]], guest=[[15, 20, 99]]), souls=dict(host=3, guest=1))
        self.assertFalse(story.absorption(row, before, 99))
        row["art"]["guest"] = [[18, 99, 20]]
        row["souls"] = dict(host=2, guest=2)
        self.assertEqual(len(story.absorption(row, before, 99)), 4)
        with self.assertRaises(Missing):
            story.souls(dict(host=3, guest=None), before)

    def test_empty_effects_are_distinct_from_an_unreadable_blessing_list(self):
        ctx = Mock()
        ctx.player_snapshot.side_effect = [{"effects": []}, {}]
        self.assertEqual(StoryActions.blessings(ctx, ""), set())
        with self.assertRaises(Inconclusive):
            StoryActions.blessings(ctx, "client")
        self.assertEqual(len(story.blessings(dict(host=[1, 2], guest=[]), dict(host=[1], guest=[2]))), 2)


class PartyScripts(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        self.registry = Registry()
        register_flows(self.registry)

    def test_cutscene_gate_releases_guest_on_disconnect_and_restores_both(self):
        ctx = self.ctx
        taken, free = {"controls": 0xFFFFFABE}, {"controls": ALL_CONTROLS}
        ctx.screen.side_effect = [taken, taken, free, free, taken, free, free, free]
        ctx.game_state.return_value = {"online": False}
        self.registry["cutscene-controls-reach-party"].run(ctx)
        ctx.disconnect_client.assert_called_once()
        ctx.rejoin_client.assert_called_once()
        self.assertEqual([c.args[2] for c in ctx.script_call.call_args_list],
                         ["DisablePlayerControls", "EnablePlayerControls"] * 2)
        self.assertEqual(ctx.cleanup_errors, [])
        with self.assertRaises(Missing):
            story.controls({}, ALL_CONTROLS)

    def test_personal_fade_and_controls_are_checked_on_a_single_marker_frame(self):
        ctx = self.ctx
        affected = dict(controls=0xFFFFFF00, imods=[FADE_TO_BLACK_IMOD])
        ctx.screen.side_effect = [affected]
        ctx.screen_marker.return_value = affected
        with self.assertRaisesRegex(Failure, "controls taken.*image modifiers"):
            scenes.scenario_player_moment_stays_theirs(ctx)
        self.assertEqual(ctx.screen.call_count, 1)
        self.assertFalse(story.moment(affected, True, ALL_CONTROLS, FADE_TO_BLACK_IMOD))
        self.assertTrue(story.shake({"shake": {"seconds": 0}}, True))

    def test_missing_graph_variable_is_not_evidence_the_host_did_not_bleed(self):
        ctx = self.ctx
        ctx.player_command.return_value = dict(values={"IsBleedingOut": False}, missing=["IsBleedingOut"])
        with self.assertRaisesRegex(Inconclusive, "IsBleedingOut"):
            scenes.bleeding(ctx, "")
        ctx.player_command.return_value["missing"] = []
        self.assertFalse(scenes.bleeding(ctx, ""))

    def test_shared_question_waits_for_the_real_call_even_after_both_movies_close(self):
        ctx = self.ctx
        clear = dict(open=False, waiting_for=None)
        question = dict(open=True, text="Accept?", buttons=[0, 1], waiting_for=1)
        ctx.player_command.side_effect = [
            dict(player_id=1), clear, clear, dict(id=27), question, dict(question, waiting_for=None),
            clear, clear, dict(done=False, value=None), dict(done=True, value=1)]
        scenes.scenario_story_box_host_answers(ctx)
        ctx.presses_box_button.assert_called_once_with("host", 1)
        self.assertEqual(ctx.player_command.call_args_list.count(
            call("host", {"cmd": "papyrus_result", "id": 27})), 2)
        self.assertTrue(story.answer(True, 1))
        with self.assertRaises(Missing):
            story.questions_clear(dict(host=clear, guest={"open": False}))

    def test_saved_greybeards_scene_requires_both_packages_in_one_poll(self):
        ctx = self.ctx
        flow = self.registry["greybeards-scene-casts-party"]
        self.assertEqual(flow.save, "LateAfterDragonRising")
        ctx.player_snapshot.side_effect = [
            {"ai_state": {"scene": 72}},
            {"ai": {"running_package": 17}}, {"ai": {"running_package": 19}},
            {"ai": {"running_package": 19}}, {"ai": {"running_package": 19}},
            {"ai_state": {"scene": 0}},
            {"ai": {"running_package": 0}}, {"ai": {"running_package": 0}}]
        flow.run(ctx)
        self.assertEqual(ctx.player_snapshot.call_count, 8)
        ctx.console_on.assert_called_once_with("", "setstage MQ105 270")
        self.assertTrue(story.scene_packages(dict(host=1, guest=1), released=True))
        with self.assertRaises(Missing):
            story.scene_packages(dict(host=0, guest=None), released=True)

    def test_saved_vision_rejects_a_mirrored_move_that_led_the_party(self):
        ctx = self.ctx
        flow = self.registry["elder-scroll-vision-reaches-party"]
        self.assertEqual(flow.save, "LateAfterElderKnowledge")
        ctx.log_mark.side_effect = [7, 12]
        ctx.my_position.side_effect = [[0, 0, 0], [0, 0, 1], [501, 0, 0], [650, 0, 0], [501, 0, 0]]
        ctx.mirrored_here.return_value = True
        ctx.log_trail.return_value = ([dict(text="Party travel to 77")], 8)
        with self.assertRaisesRegex(Failure, "Party travel to 77"):
            flow.run(ctx)
        ctx.mirrored_here.assert_called_once_with("client", 12, "ObjectReference.MoveTo")
        ctx.log_trail.assert_called_once_with("", 7)
        self.assertTrue(story.vision_move([0, 0, 500], [0, 0, 0]))
        self.assertTrue(story.together(dict(host=[0, 0, 300], guest=[0, 0, 0])))
        with self.assertRaises(Missing):
            story.together(dict(host=[], guest=[]))

    def test_save_precondition_does_not_join_two_different_snapshots(self):
        ctx = self.ctx
        ctx.quest_snapshot.side_effect = [dict(flags=0, done=[]), dict(flags=1, done=[20])]
        with self.assertRaisesRegex(Inconclusive, "LateAfter"):
            StoryActions.needs_quest(ctx, 72, "Voice", "LateAfter")
        self.assertEqual(ctx.quest_snapshot.call_count, 1)

    def test_baseline_vampire_uses_the_archived_papyrus_property_name_and_repeat_timer(self):
        row = dict(variables={"::vampirestatus_var": 1}, timers=["RegisterForUpdateGameTime"])
        self.assertFalse(story.stored_hunger(row))
        self.assertEqual(len(story.stored_hunger(dict(variables={"VampireStatus": 2},
                                                      timers=["RegisterForSingleUpdateGameTime"]))), 2)
        with self.assertRaises(Missing):
            story.stored_hunger(dict(variables=row["variables"]))
        self.assertEqual(len(story.vampire_flags(dict(host=1, guest=0))), 2)
        self.assertEqual(len(story.mortal(dict(race=4, ability=True, status=1), 8)), 3)

    def test_saved_guest_id_and_host_stage_are_checked_on_every_hunger_change(self):
        rows = dict(host=dict(id=1, vampire_stage=0), guest=dict(id=2, vampire_stage=2))
        self.assertFalse(story.vampire_records(rows, 2, 2))
        wrong = dict(host=dict(id=1, vampire_stage=1), guest=dict(id=9, vampire_stage=0))
        self.assertEqual(len(story.vampire_records(wrong, 2, 2)), 3)
        self.ctx.player_command.return_value = dict(player=1, characters=[rows["guest"], rows["host"]])
        self.assertEqual(personal_scripts.saved_stage(self.ctx, 2, 2), 2)

    def test_the_new_vampire_copy_must_be_ready_and_playing(self):
        copy = dict(mode="copy", model=True, root=[0, 0, 0], dead=False, ready=True, registration=8,
                    graph_tick=9, looks=True, outfit=True, hands=True, state=True, process=True, race=2)
        self.assertFalse(story.vampire_copy([copy], 2))
        self.assertTrue(story.vampire_copy([copy, copy], 2))
        for key in ("model", "ready", "looks", "outfit", "hands", "state", "process"):
            with self.subTest(key=key):
                self.assertTrue(story.vampire_copy([copy | {key: False}], 2))
        self.assertEqual(len(story.vampire_copy([dict(copy, graph_tick=0, registration=0, race=3)], 2)), 3)

    def test_stage_abilities_race_and_day_threshold_are_independent(self):
        abilities = personal_scripts.ABILITIES
        row = dict(race=5, vampire_stage=2, player_is_vampire=1, spells=[abilities[1]], days_since_feed=1)
        self.assertFalse(story.vampire(row, 2, abilities, 5))
        self.assertFalse(story.hunger(row))
        wrong = dict(row, vampire_stage=1, player_is_vampire=0, spells=[abilities[0]], days_since_feed=0.999)
        self.assertEqual(len(story.vampire(wrong, 2, abilities, 6)), 5)
        self.assertTrue(story.hunger(wrong))
        for spells in (None, [None], ["0:ED099"]):
            with self.assertRaises(Missing):
                story.vampire(dict(row, spells=spells), 0, abilities)

    def test_unavailable_character_during_race_swap_restores_clock_without_repeating_input(self):
        ctx = self.ctx
        ctx.player_command.return_value = {"game": {"time": {"scale": 12.5}}}
        ctx.game.return_value.rpc.side_effect = [
            dict(ok=False, error="missing player race"),
            dict(ok=True, race=3, vampire_stage=1, player_is_vampire=1, spells=[personal_scripts.ABILITIES[0]])]
        with patch.object(personal_scripts, "monotonic", side_effect=[1, 1.2, 1.5]):
            self.assertEqual(personal_scripts.advance(ctx, "turn", 1)["race"], 3)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)
        self.assertEqual(ctx.console_on.call_args_list, [
            call("host", "set timescale to 10000"), call("host", "set timescale to 12.5")])


class Rewards(unittest.TestCase):
    def test_turn_in_activates_the_pickers_speaker_once_and_waits_for_the_real_topic(self):
        for game, target in (("", 41), ("client", 57)):
            ctx = Mock(wait_for=wait, failure=Failure)
            opening = dict(speaker=target, menu=True, options=[])
            offered = dict(opening, options=[dict(topic=12, info=34, text="Return the lute")])
            ctx.dialogue.side_effect = [opening, opening, offered]
            turn_in.turn_in(ctx, game, 41, 57, 12)
            ctx.activate_on.assert_called_once_with(game, target)
            ctx.pick_with_keys.assert_called_once_with(game, 12)
            self.assertEqual(ctx.dialogue.call_count, 3)
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.return_value = offered
        with self.assertRaisesRegex(Failure, "30s.*topic"):
            turn_in.turn_in(ctx, "client", 41, 57, 13)
        ctx.pick_with_keys.assert_not_called()
        ctx.activate_on.assert_called_once_with("client", 57)

    def test_blocked_giver_is_released_without_losing_the_staging_error(self):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.host_npc_state.return_value = dict(session_id=-1)
        ctx.release_host_npc.side_effect = Failure("release")
        with self.assertRaisesRegex(Inconclusive, "unassigned session"):
            turn_in.stage_giver(ctx, 41)
        ctx.release_host_npc.assert_called_once_with(41)
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["release"])

    def test_completion_needs_every_native_event_even_when_journals_match(self):
        row = dict(host=dict(runs=2), guest=dict(runs=0, stages=2, items_done=1, completions=1))
        self.assertFalse(rewards.completion(row))
        wrong = dict(host=dict(runs=0), guest=dict(runs=1, stages=0, items_done=0, completions=2))
        self.assertEqual(len(rewards.completion(wrong)), 5)
        for value in (None, True, -1):
            with self.assertRaises(Missing):
                rewards.completion(dict(row, guest=dict(row["guest"], completions=value)))

    def test_all_twelve_skill_changes_are_replayed_after_the_marker(self):
        names = turn_in.LUTE_SKILLS.values()
        before = {"": dict.fromkeys(names, 25), "client": dict.fromkeys(names, 40)}
        after = {"": dict.fromkeys(names, 26), "client": dict.fromkeys(names, 41)}
        self.assertFalse(rewards.lute_rewards(after, before))
        after[""]["Sneak"] = 25
        after["client"]["Alchemy"] = 42
        problems = rewards.lute_rewards(after, before)
        self.assertEqual(len(problems), 2)
        self.assertIn("host Sneak", problems[0])
        self.assertIn("client Alchemy", problems[1])

    def test_calibration_uses_matching_sample_and_never_reissues_advance_skill(self):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.skill.side_effect = [(20, 1), (30, 1), (25, 2), (25, 2.25), (40, 1), (40, 1.5),
                                 (25, 2.25), (40, 1.5), (25, 2.5), (40, 2), (25, 2.5), (40, 2)]
        turn_in.skill_input(ctx)
        self.assertEqual(ctx.player_script_call.call_count, 2)
        ctx.script_call.assert_called_once_with("", "Game", "AdvanceSkill", ["Alteration", 0.25])
        self.assertEqual(ctx.skill.call_count, 12)
        self.assertEqual(ctx.cleanup_errors, [])

    def test_calibration_threshold_blocks_setup_and_a_duplicate_gain_fails(self):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.skill.side_effect = [(20, 1), (30, 1), (25, 20), (26, 0)]
        with self.assertRaisesRegex(Inconclusive, "threshold"):
            turn_in.skill_input(ctx)
        ctx.script_call.assert_not_called()
        gains = {"": 0.125, "client": 0.25}
        before = {"": [25, 0], "client": [40, 0]}
        good = {"": [25, 0.1251], "client": [40, 0.25]}
        self.assertFalse(rewards.calibrated_gains(good, before, gains))
        wrong = {"": [25, 0.25], "client": [41, 0.5]}
        self.assertEqual(len(rewards.calibrated_gains(wrong, before, gains)), 3)

    def test_both_claw_pickers_and_party_gold_use_the_original_two_balances(self):
        before = {"": 1, "client": 2}
        for picker, after in (("", {"": 1, "client": 3}), ("client", {"": 2, "client": 2})):
            self.assertFalse(rewards.claws(after, before, picker))
            self.assertEqual(len(rewards.claws({"": 0, "client": 1}, before, picker)), 2)
        self.assertTrue(rewards.paid(4, 4))
        self.assertFalse(rewards.paid(5, 4))
        ctx = Mock(wait_for=wait, failure=Failure)
        good = {"host player": 0, "client copy": 0, "client player": 2, "host copy": 2}
        ctx.carried_gold.return_value = good
        self.assertEqual(StoryActions.player_golds(ctx), {"": 0, "client": 2})
        ctx.carried_gold.side_effect = [good | {"host copy": 0, "client copy": 5}] * 3
        with self.assertRaisesRegex(Failure, "client copy.*host copy"):
            StoryActions.wait_golds(ctx, "pay", before)
        self.assertEqual(ctx.carried_gold.call_count, 4)

    def test_mara_console_distinguishes_absent_perk_from_unreadable_response(self):
        ctx = Mock()
        ctx.console_on.side_effect = [[">> 1.0"], [">> 0"], []]
        self.assertIs(turn_in.has_perk(ctx, "", 5, 9), True)
        self.assertIs(turn_in.has_perk(ctx, "", 5, 9), False)
        self.assertIsNone(turn_in.has_perk(ctx, "", 5, 9))

    def test_giver_staging_compares_horizontal_distance_only(self):
        self.assertFalse(rewards.on_stage([39, 0, 100], [0, 0, 0], 40))
        self.assertTrue(rewards.on_stage([40, 0, 0], [0, 0, 0], 40))
        with self.assertRaises(Missing):
            rewards.on_stage([], [0, 0, 0], 60)
