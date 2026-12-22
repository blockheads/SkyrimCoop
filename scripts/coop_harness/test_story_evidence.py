"""Offline replay of the story, journal, scripted effects and reward checkpoints."""
import json
import unittest
from unittest.mock import Mock, call, patch

from .actions import cutscenes, dragon_souls, forge, native_quests, quest_references, valdr, wedding
from .actions import story as story_actions
from .actions.story import StoryActions
from .checks import Missing, crafting, quests, rewards, story
from .checks.inventory import after_payment, balances
from .common import (
    CR03_QUEST,
    ACTIVATE_KEY, ALL_CONTROLS, CREATED_ID, CREATE_YES, DOWN_KEY, EMBERSHARD_REFS, ENC_DRAGON,
    FADE_TO_BLACK_IMOD, GOLD, LUTE_QUEST, SHRINES, STONE_CANCEL, STORY_NODE_PASSED, VILKAS, VOLUNRUUD_AXE,
)
from .errors import Inconclusive, TestFailure as Failure
from .registrations import register_flows
from .registry import Registry
from .actions import personal_scripts
from .actions import rewards as turn_in
from .test_live_oracles import wait


def journal(stage=20, **changes):
    return dict(flags=1, stage=stage, done=[stage], objectives=[[stage, 1]], listed=1, roles=[[3, False, 99]],
                history=[[stage, 0]], fragments=0, stages=0, skipped=0) | changes


class Journals(unittest.TestCase):
    def test_admission_never_dispatches_a_guest_stage_or_fragment(self):
        host = journal(15, stages=1)
        self.assertFalse(quests.before_admission(dict(host=host, guest=journal(0))))
        rows = dict(host=host, guest=journal(15))
        self.assertFalse(quests.admitted(rows))
        self.assertEqual(len(quests.admitted(dict(host=host, guest=journal(15, fragments=1, stages=1)))), 2)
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
        # 20261220-042909: the host's start still at 0x81, its created pelt not yet in its alias.
        self.assertTrue(quests.radiant(dict(host=journal(flags=0x81), guest=journal())))
        for roles in ([], [[0, False, 0x14]], [[3, True, 7]]):
            self.assertTrue(quests.radiant(dict(host=journal(roles=roles), guest=journal(roles=roles))))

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

    def test_wrong_attacker_cannot_be_hidden_by_the_trial_pass_stage(self):
        self.assertFalse(quests.trial(dict(done=[10])))
        self.assertTrue(quests.trial(dict(done=[10]), passed=True))
        self.assertFalse(quests.trial(dict(done=[10, 150]), passed=True))
        self.assertTrue(quests.trial(dict(done=[10, 110, 150]), passed=True))

    def test_failed_arm_still_stops_both_quest_probes(self):
        ctx = Mock(failure=Failure, cleanup_errors=[])
        ctx.player_command.side_effect = [{}, Failure("guest arm"), Failure("host stop"), {}]
        with patch.object(native_quests.population, "fresh"), self.assertRaisesRegex(Failure, "guest arm"):
            with native_quests.fresh_quests(ctx):
                self.fail("a failed arm reached the scenario")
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
            native_quests.SharedQuest(ctx, "BardsCollegeLute", LUTE_QUEST).expect_completed()
        ctx.player_command.assert_not_called()


class SharedStories(unittest.TestCase):
    """One quest stage, role or marriage that both journals have to agree on."""

    def test_a_stage_runs_once_on_the_host_and_only_reaches_the_guest(self):
        host, guest = journal(105, flags=0x40, stages=1, fragments=1), journal(105, flags=0x40, stages=1, skipped=1)
        self.assertFalse(quests.failed_once(dict(host=host, guest=guest), 105))
        for who, change, count in (("host", dict(stages=2, fragments=2), 2), ("host", dict(fragments=0), 1),
                                   ("guest", dict(fragments=1, skipped=0), 2), ("guest", dict(stages=0, skipped=0), 2),
                                   ("guest", dict(flags=1), 1), ("guest", dict(done=[10]), 2)):
            rows = dict(host=dict(host), guest=dict(guest))
            rows[who].update(change)
            with self.subTest(who=who, change=change):
                self.assertEqual(len(quests.failed_once(rows, 105)), count)
        alive = dict(host=dict(host, flags=1), guest=dict(guest, flags=1))
        self.assertFalse(quests.advanced_once(alive, 105))
        self.assertEqual(len(quests.failed_once(alive, 105)), 1)
        untouched = journal(10)
        self.assertGreaterEqual(len(quests.failed_once(dict(host=untouched, guest=untouched), 105)), 6)
        with self.assertRaisesRegex(Missing, "skipped"):
            quests.advanced_once(dict(host=host, guest=dict(guest, skipped=None)), 105)

    def test_equal_journals_at_the_wrong_stage_are_not_a_start(self):
        self.assertFalse(quests.ready_at(dict(host=journal(10), guest=journal(10)), 10))
        self.assertTrue(quests.ready_at(dict(host=journal(20), guest=journal(20)), 10))
        self.assertTrue(quests.ready_at(dict(host=journal(10), guest=journal(0)), 10))

    def test_valdr_dies_once_and_his_probe_is_always_released(self):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.game.return_value.read_status.return_value = dict(session=dict(world_ready=True))
        ctx.actors_on.return_value = {"91": dict(dead=True)}
        rows = dict(host=journal(105, flags=0x40, stages=1, fragments=1),
                    guest=journal(105, flags=0x40, stages=1, skipped=1))
        ctx.player_command.side_effect = lambda who, request: rows[who]
        flow = registered()["death-stage-runs-once"]
        self.assertEqual((flow.fixture, flow.cell), ("loaded", "QASmoke"))
        with patch.object(native_quests, "prepare_valdr", return_value=(91, (0, 1))):
            flow.run(ctx)
            ctx.console_on.assert_called_once_with("host", f"{native_quests.VALDR:X}.kill")
            rows["guest"] = dict(rows["guest"], fragments=1, skipped=0)
            with self.assertRaisesRegex(Failure, "fails the quest once.*guest fragments"):
                flow.run(ctx)
            ctx.actors_on.return_value = {"91": dict(dead=False)}
            with self.assertRaisesRegex(Failure, "sees Valdr die"):
                flow.run(ctx)
        self.assertEqual(ctx.player_command.call_args_list[-1],
                         call("guest", dict(cmd="quest_status", quest=valdr.MOSS_MOTHER, stop=True)))

    def target(self, said=None, **changes):
        """The Companions job, the pelt it names held by the host alone."""
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.in_memory.return_value = False
        ctx.game.return_value.rpc.return_value = dict(ok=True)
        ctx.player_command.return_value = dict(ok=True, let_go=True)
        ctx.global_value.return_value = 1
        spawn, pelt = quest_references.CR03_SPAWN_ALIAS, quest_references.CR03_PELT_ALIAS
        ctx.quest_snapshot.return_value = dict(aliases={spawn: (EMBERSHARD_REFS[0], "")}, bases={pelt: 0x3AD52})
        self.roles = {who: dict(flags=1, stage=10, done=[10], objectives={10: 1}, locations={},
                                aliases={1: 0x1A697, pelt: item, spawn: EMBERSHARD_REFS[0]})
                      for who, item in (("", ("created", 0x3AD52)), ("client", 0))}
        ctx.synced_quest.side_effect = lambda who, _: self.roles[who]
        ctx.configure_mock(**changes)
        said = said or dict(host=["Collect Bear Pelts (1/5)"], guest=["Collect Bear Pelts (1/5)"])
        journals = patch.object(quest_references, "objectives", return_value=said)
        journals.start()
        self.addCleanup(journals.stop)
        return ctx

    def test_an_unvisited_target_loads_on_both_games_before_and_after_the_job_forgot_it(self):
        ctx = self.target()
        run(ctx, "stale-alias-reference-loads")
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)
        self.assertEqual([c.args[0] for c in ctx.quest_snapshot.call_args_list], ["host"] + ["host", "guest"] * 2 + ["host"])
        ctx.console_on.assert_any_call("host", "player.additem 3AD52 1")
        ctx.host_loads_party.assert_called_once_with(quick=False)
        ctx.console_on.assert_called_with("host", "stopquest CR03")
        self.assertFalse(ctx.cleanup_errors)

    def test_a_target_the_guest_never_loaded_fails_and_an_unreleased_one_proves_nothing(self):
        filled = dict(aliases={quest_references.CR03_SPAWN_ALIAS: (EMBERSHARD_REFS[0], "")},
                      bases={quest_references.CR03_PELT_ALIAS: 0x3AD52})
        ctx = self.target(**{"quest_snapshot.side_effect": lambda who, _: filled if who == "host" else dict(aliases={})})
        with self.assertRaisesRegex(Failure, "guest.*in the role"):
            run(ctx, "stale-alias-reference-loads")
        ctx = self.target(**{"player_command.return_value": dict(ok=True, let_go=False)})
        with self.assertRaisesRegex(Inconclusive, "let_go"):
            run(ctx, "stale-alias-reference-loads")
        self.assertEqual(ctx.game.return_value.rpc.call_count, 1)
        with self.assertRaisesRegex(Inconclusive, "Embershard"):
            run(self.target(**{"in_memory.return_value": True}), "stale-alias-reference-loads")

    def test_the_job_is_accepted_only_once_the_host_has_its_pelt_and_counts_by_itself(self):
        ctx = self.target()
        run(ctx, "stale-alias-reference-loads")
        ctx.script_answer.assert_called_once_with("host", "CR03QuestScript", "Accepted", on=CR03_QUEST)
        self.assertNotIn(("host", "setstage CR03 10"), [c.args for c in ctx.console_on.call_args_list])

        ctx = self.target()
        empty = dict(ctx.quest_snapshot.return_value, bases={})
        ctx.quest_snapshot.return_value = empty
        with self.assertRaisesRegex(Inconclusive, "sample pelt"):
            run(ctx, "stale-alias-reference-loads")
        ctx.script_answer.assert_not_called()

        ctx = self.target()
        ctx.script_answer.side_effect = Inconclusive("CR03QuestScript.Accepted returns: not finished")
        with self.assertRaisesRegex(Inconclusive, "Accepted returns"):
            run(ctx, "stale-alias-reference-loads")

        ctx = self.target()
        ctx.global_value.return_value = 0
        with self.assertRaisesRegex(Inconclusive, "counts the pelt"):
            run(ctx, "stale-alias-reference-loads")

    def test_the_guests_journal_names_the_pelt_and_the_counts(self):
        host = ["Collect Bear Pelts (1/5)"]
        for guest in (["Collect [...]s ([...]/[...])"], ["Collect Bear Pelts (0/5)"], ["Collect Wolf Pelts (1/5)"], []):
            with self.assertRaisesRegex(Failure, "both journals say the same"):
                run(self.target(dict(host=host, guest=guest)), "stale-alias-reference-loads")
        with self.assertRaisesRegex(Inconclusive, "not worded"):
            run(self.target(dict(host=["Collect [...]s"], guest=["Collect [...]s"])), "stale-alias-reference-loads")
        self.assertTrue(quests.same_words(dict(host=["Collect Bear Pelts (0/5)"], guest=["Collect Bear Pelts (0/5)"]), "(1/"))

    def test_only_a_created_item_the_guest_also_names_may_stay_out_of_its_role(self):
        self.target()
        pelt, spawn = quest_references.CR03_PELT_ALIAS, quest_references.CR03_SPAWN_ALIAS
        same = dict(host=["Collect Bear Pelts (0/5)"], guest=["Collect Bear Pelts (0/5)"])
        rows = dict(host=self.roles[""], guest=self.roles["client"])
        self.assertFalse(quests.job_problems(rows, same, pelt))
        other = dict(same, guest=["Collect [...]s ([...]/[...])"])
        self.assertEqual(len(quests.job_problems(rows, other, pelt)), 2)  # the words, and the role is no longer excused
        for alias, value in ((spawn, 0), (1, 0), (pelt, ("created", 0x3AD74)), (pelt, 0x1234)):
            guest = dict(rows["guest"], aliases=rows["guest"]["aliases"] | {alias: value})
            self.assertTrue(quests.job_problems(dict(rows, guest=guest), same, pelt), (alias, value))
        host = dict(rows["host"], aliases=rows["host"]["aliases"] | {pelt: 0x1234})
        self.assertTrue(quests.job_problems(dict(rows, host=host), same, pelt))  # a shared reference is never excused

    def married(self, *, ranks=(4, 4), guest_lines=(wedding.COOK_FOR_ME,), earlier=0):
        """Ysolda's two quests, what she is to each player and what she lets each one say."""
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.game.return_value.read_status.return_value = dict(session=dict(world_ready=True))
        her = {"host": wedding.YSOLDA, "guest": wedding.YSOLDA}  # a placed NPC has one id in both games
        state = dict(talking=None, vows=False, home=False)

        def command(who, request):
            if request["cmd"] == "relationship_rank":
                self.assertEqual((request["actor"], request["other"]), (her[who], 0x14))
                return dict(result=ranks[who == "guest"] if state["vows"] else earlier)
            if request.get("stop") or request.get("arm"):
                return {}
            stage = 0 if request["quest"] == wedding.WEDDING or not state["home"] else wedding.HOME_CHOSEN
            # 20261220-050058: the guest's quest runs with its own alias empty, and shows the host's role.
            role = [[wedding.SPOUSE, False, her[who]]]
            return journal(stage, roles=role, native_roles=role if who == "host" else [])

        def lines(who):
            if state["talking"] != who:
                return dict(menu=False, speaker=0, shared=dict(id=0))
            offered = ([wedding.LIVE_AT_HERS] if not state["home"] else
                       guest_lines if who == "guest" else [wedding.COOK_FOR_ME])
            return dict(menu=True, speaker=her[who], shared=dict(id=0), swf=dict(cursor=offered[0], state=1),
                        options=[dict(topic=topic, info=7, text="") for topic in offered])

        def picked(who, speaker, topic):
            self.assertEqual((who, speaker, topic), ("guest", wedding.YSOLDA, wedding.LIVE_AT_HERS))
            state.update(home=True, talking=None)

        ctx.player_command.side_effect = command
        ctx.dialogue.side_effect = lines
        ctx.activate_on.side_effect = lambda who, form: state.update(talking=who)
        ctx.script_answer.side_effect = lambda *_, **__: state.update(vows=True)
        patches = (patch.object(wedding.population, "fresh"),
                   patch.object(wedding.native_quests, "guest_speaker", return_value=wedding.YSOLDA),
                   patch.object(wedding.native_followers, "pick_line", side_effect=lambda _, *a: picked(*a)),
                   patch.object(wedding.native_followers, "close", side_effect=lambda _: state.update(talking=None)),
                   patch.object(wedding.followers, "offers", side_effect=offered_to))
        for each in patches:
            each.start()
            self.addCleanup(each.stop)
        try:
            run(ctx, "marriage-is-the-partys")
        finally:
            for each in patches:
                each.stop()
        return ctx

    def test_the_ceremony_marries_the_party_and_both_spouses_get_their_lines(self):
        ctx = self.married()
        # The host's story ends the ceremony. The guest's own part is the line it picks about where to live.
        ctx.script_answer.assert_called_once_with(
            "host", "Quest", "SetCurrentStageID", [wedding.MARRIED], on=wedding.WEDDING)
        ctx.player_script_call.assert_not_called()
        ctx.script_call.assert_called_once_with(
            "host", "Keyword", "SendStoryEvent", [None, {"form": wedding.YSOLDA}, None, 0, 0], on=wedding.WEDDING_STORY)
        self.assertEqual([c.args for c in ctx.activate_on.call_args_list],
                         [("guest", wedding.YSOLDA), ("host", wedding.YSOLDA), ("guest", wedding.YSOLDA)])
        self.assertFalse(ctx.cleanup_errors)

    def test_a_host_only_marriage_fails_by_rank_or_by_the_guests_lines(self):
        for changes, error, detail in ((dict(ranks=(4, 0)), Failure, "guest rank 0"),
                                       (dict(guest_lines=(5,)), Failure, r"\[guest\] can ask her to cook"),
                                       (dict(ranks=(4, None)), Inconclusive, "guest rank"),
                                       (dict(earlier=4), Inconclusive, "already the host's lover")):
            with self.subTest(changes=changes), self.assertRaisesRegex(error, detail):
                self.married(**changes)

    def test_a_marriage_to_someone_else_on_the_guest_is_seen_in_the_role(self):
        refs = dict(host=5, guest=5)
        role = [[0, False, 5]]
        rows = dict(host=journal(0, roles=role, native_roles=role), guest=journal(0, roles=role, native_roles=[]))
        self.assertFalse(quests.about(rows, 0, refs))
        rows["guest"]["roles"] = [[0, False, 92]]
        self.assertIn("[0, False, 5] in guest shown roles [[0, False, 92]] False, expected True",
                      quests.about(rows, 0, refs))
        rows["guest"]["roles"] = None
        with self.assertRaises(Missing):
            quests.about(rows, 0, refs)

    def test_the_host_has_to_fill_the_role_itself(self):
        role = [[0, False, 5]]
        rows = dict(host=journal(0, roles=role, native_roles=[]), guest=journal(0, roles=role, native_roles=[]))
        self.assertEqual(quests.about(rows, 0, dict(host=5, guest=5)),
                         ["[0, False, 5] in host native roles [] False, expected True"])


def offered_to(state, speaker, topic, info):
    """The menu's own highlight checks have their tests with the followers."""
    if state["menu"] and state["speaker"] == speaker and any(o["topic"] == topic for o in state["options"]):
        return []
    return [f"no topic {topic:X}"]


def registered():
    registry = Registry()
    register_flows(registry)
    return registry


def run(ctx, name):
    registered()[name].run(ctx)


class StoryManager(unittest.TestCase):
    def arrival(self, *drains, order=((7, True), (9, False)), started=False):
        """The host raises ticket 7 for the guest's character (form 42) and 9 for its own player."""
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.client_on_host.return_value = 42
        ctx.engine_events.return_value = ([], 102)
        ctx.player_cell.side_effect = [1, 1, 2, 2]
        ctx.story_processing_order.return_value = list(order)
        ctx.story_event_outcome.side_effect = [None, started]
        traces = {"host": [dict(captured=[], outcomes=[]), *drains],
                  "guest": [dict(captured=[], outcomes=[]), dict(captured=[[3, 5, 4, 20]], outcomes=[])]}
        ctx.player_command.side_effect = lambda who, request: {} if "on" in request else traces[who].pop(0)
        return ctx

    def test_arrivals_merge_drains_without_reselecting_tickets_or_rereading_order(self):
        ctx = self.arrival(dict(captured=[[3, 5, 7, 42]], outcomes=[]), dict(captured=[[3, 5, 9, 20]], outcomes=[]),
                           dict(captured=[[5, 6, 11, 42]], outcomes=[[7, STORY_NODE_PASSED, 1]]))
        run(ctx, "guest-location-change-starts-story")
        ctx.story_processing_order.assert_called_once_with("host", {7, 9}, 102)
        self.assertEqual(ctx.story_event_outcome.call_count, 2)
        self.assertEqual([c.args[1]["on"] for c in ctx.player_command.call_args_list if "on" in c.args[1]],
                         [True, True, False, False])
        ctx.both_go.assert_called_once()

    def test_missing_node_probe_differs_from_a_node_that_never_passed(self):
        for outcome, kind in ((None, Inconclusive), ([], Failure)):
            ctx = self.arrival(dict(captured=[[3, 5, 7, 42], [3, 5, 9, 20]], outcomes=outcome),
                               dict(captured=[], outcomes=outcome))
            with self.assertRaises(kind) as error:
                run(ctx, "guest-location-change-starts-story")
            self.assertIs(type(error.exception), kind)

    def test_a_guest_that_starts_its_own_quest_or_raises_no_arrival_fails(self):
        host = (dict(captured=[[3, 5, 7, 42], [3, 5, 9, 20]], outcomes=[]),
                dict(captured=[], outcomes=[[7, STORY_NODE_PASSED, 1]]))
        with self.assertRaisesRegex(Failure, "guest starts no quest"):
            run(self.arrival(*host, started=True), "guest-location-change-starts-story")
        ctx = self.arrival(*host)
        ctx.client_on_host.return_value = 42
        traces = ctx.player_command.side_effect
        ctx.player_command.side_effect = lambda who, request: (
            dict(captured=[], outcomes=[]) if who == "guest" and "on" not in request else traces(who, request))
        with self.assertRaisesRegex(Failure, "no guest arrival"):
            run(ctx, "guest-location-change-starts-story")

    def test_a_truncated_event_history_cannot_show_a_processed_ticket(self):
        ctx = Mock()
        ctx.player_command.return_value = dict(events=[], truncated=True)
        with self.assertRaisesRegex(Inconclusive, "incomplete"):
            StoryActions.story_processing_order(ctx, "", {9}, 5)

    def test_first_and_second_arrival_each_report_their_own_violation(self):
        self.assertEqual(len(story.arrival_order([[3, False], [5, True]])), 2)
        self.assertTrue(story.processed([[3, True], [3, False]], [3, 5]))
        self.assertFalse(story.arrival_order([[3, True], [5, False]]))
        self.assertTrue(story.node_passed(dict(outcomes=[[8, STORY_NODE_PASSED, 1]]), 7, STORY_NODE_PASSED))

    def test_souls_require_all_art_a_directed_guest_stream_and_exact_final_gains(self):
        before = dict(host=2, guest=0)
        row = dict(art=dict(host=[[15, 20, 43]], guest=[[15, 20, 99]]), souls=dict(host=3, guest=1))
        self.assertFalse(story.absorption(row, before, 99))
        row["art"]["guest"] = [[18, 99, 20]]
        row["souls"] = dict(host=2, guest=2)
        self.assertEqual(len(story.absorption(row, before, 99)), 4)
        with self.assertRaises(Missing):
            story.souls(dict(host=3, guest=None), before)

    def test_a_host_screen_without_absorb_art_is_a_problem(self):
        row = dict(art=dict(host=[], guest=[[15, 20, 99]]), souls=dict(host=3, guest=1))
        self.assertEqual(story.absorption(row, dict(host=2, guest=0), 99), ["host showed no absorb art"])

    def test_empty_effects_are_distinct_from_an_unreadable_blessing_list(self):
        ctx = Mock()
        ctx.player_snapshot.side_effect = [{"effects": []}, {}]
        self.assertEqual(StoryActions.blessings(ctx, ""), set())
        with self.assertRaises(Inconclusive):
            StoryActions.blessings(ctx, "client")
        self.assertEqual(len(story.blessings(dict(host=[1, 2], guest=[]), dict(host=[1], guest=[2]))), 2)


class Smithing(unittest.TestCase):
    """The guest at a forge with two categories. The dagger sits in the second one, behind a greyed-out recipe."""

    ENTRIES = (dict(text="Hinge", filterFlag=1, enabled=True), dict(text="Iron Helmet", filterFlag=2, enabled=False),
               dict(text="Iron Dagger", filterFlag=2, enabled=True))

    def lesson(self, *, host_gain=0, record=1, stage=20, stories=(1, 0), enabled=True, guest=None):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.game.return_value.read_status.side_effect = lambda **_: dict(
            session=dict(world_ready=True), menus=["MessageBoxMenu"] if state["asking"] else ["Crafting Menu"])
        state = dict(panel=2, category=1, asking=False, made=0, armed=False)

        def command(who, request):
            if request["cmd"] == "form":
                return dict(name="Iron Dagger")
            if request["cmd"] == "guest_item_count":
                return dict(count=record if state["made"] else 0)
            if request["cmd"] != "quest_status" or request.get("stop"):
                return {}
            if not state["made"]:
                return journal(10)
            done = dict(stage=stage, done=[10, stage], stages=1)
            return journal(**done, fragments=1) if who == "host" else journal(**done, skipped=1) | (guest or {})

        def key(who, code):
            self.assertEqual(who, "guest")
            if state["panel"] == 1 and code == DOWN_KEY:
                self.assertLessEqual(ctx.tap_key.call_count, 3, "cycled through the categories twice")
                state["category"] = 3 - state["category"]
            elif code == forge.MENU_LEFT_KEY:
                state["panel"] = 1
            elif state["panel"] == 1 and code == ACTIVATE_KEY:
                state["panel"] = 2
            else:
                state["asking"] = True

        def menu(who, name, path):
            return float(state["category"] if path.endswith("flag") else state["panel"])

        def entry(who, path):
            if path == "entryList.length":
                return float(len(self.ENTRIES))
            _, index, key = path.split(".")
            return dict(self.ENTRIES[int(index)], **({} if enabled else dict(enabled=False)))[key]

        ctx.player_command.side_effect = command
        ctx.tap_key.side_effect = key
        ctx.menu_var.side_effect = menu
        ctx.crafting_entries.side_effect = entry
        ctx.presses_box_button.side_effect = lambda *_: state.update(asking=False, made=1)
        ctx.item_count.side_effect = lambda who, holder, item: state["made"] * (1 if who == "guest" else host_gain)
        ctx.quest_fragments.side_effect = lambda who, quest: dict(zip(("host", "guest"), stories))[who]
        run(ctx, "guest-craft-raises-story")
        return ctx

    def station(self, crosshairs, spots=None):
        """A forge on the floor at height 10. `crosshairs` answers each camera read, `spots` each side's placement."""
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.world_state.return_value = {forge.FORGE: dict(position=[0, 0, 10])}
        ctx.place_before.side_effect = spots or (lambda *args: dict(position=[0, 90, 10]))
        ctx.camera.side_effect = crosshairs
        ctx.camera_report.side_effect = lambda instance: f"looking at {ctx.camera.call_count}"
        ctx.player_command.side_effect = lambda who, request: {}
        ctx.game.return_value.read_status.side_effect = lambda **_: dict(session=dict(world_ready=True),
                                                                           menus=["Crafting Menu"])
        return ctx

    def open_station(self, ctx):
        with patch("coop_harness.actions.story.wait_menu"), patch("coop_harness.actions.story.until"):
            StoryActions.open_crafting_station(ctx, "guest", forge.FORGE, "forge")

    def test_the_crosshair_reaches_the_station_a_few_frames_after_the_turn(self):
        # guest-craft-raises-story (12-17 02:44, 14:01, 12-18 09:59): each side was judged by one camera read taken
        # straight after the turn, and no side ever passed.
        ctx = self.station([dict(crosshair=0, state=0)] * 2 + [dict(crosshair=forge.FORGE, state=0)])
        self.open_station(ctx)
        self.assertEqual(ctx.place_before.call_count, 1)
        ctx.turn_to.assert_not_called()

    def test_a_station_whose_foot_is_bare_floor_is_found_by_looking_up_its_body(self):
        # 20261220-051025 (pair 2): the forge's origin is the floor before it, 153 units from the eye at 90 units, and
        # the look there met the floor. North and east of it the spot was 57 and 59 units up, on the forge.
        spots = iter([[0, 90, 66.6], [90, 0, 69.2], [0, -90, 10]])
        ctx = self.station(lambda instance: dict(crosshair=forge.FORGE if ctx.turn_to.call_count == 2 else 0, state=0),
                           lambda *args: dict(position=next(spots)))
        self.open_station(ctx)
        self.assertEqual([c.args[3] for c in ctx.place_before.call_args_list], [0, 90, 180])
        ctx.face.assert_called_once_with("guest", forge.FORGE)
        self.assertEqual([c.kwargs["pitch"] for c in ctx.turn_to.call_args_list], list(story_actions.STATION_PITCHES))
        ctx.tap_key.assert_called()

    def test_a_station_no_view_reaches_names_every_view(self):
        spots = iter([[0, 90, 66.6], [90, 0, 10], [0, -90, 10], [-90, 0, 10]])
        ctx = self.station(lambda instance: dict(crosshair=0x14, state=0), lambda *args: dict(position=next(spots)))
        with self.assertRaisesRegex(Inconclusive, r"no view of the forge.*: 0: stands 57 units above the station's foot; "
                                                  r"90 at its foot: looking at 3; .*; 270 looking 30 down: looking at 27"):
            self.open_station(ctx)
        self.assertEqual(ctx.place_before.call_count, 4)
        self.assertEqual(ctx.turn_to.call_count, 6)
        ctx.tap_key.assert_not_called()
        ctx = self.station(lambda instance: dict(crosshair=0, state=0))
        ctx.world_state.return_value = {}
        with self.assertRaisesRegex(Inconclusive, "cannot read where the forge stands"):
            self.open_station(ctx)
        ctx.place_before.assert_not_called()

    def test_a_spot_on_top_of_the_station_is_not_beside_it(self):
        self.assertFalse(crafting.beside([0, 90, 10.4], [0, 0, 10]))
        self.assertEqual(crafting.beside([0, 90, 66.6], [0, 0, 10]), ["stands 57 units above the station's foot"])
        for spot in ((), [0, 90, None]):
            with self.assertRaises(Missing):
                crafting.beside(spot, [0, 0, 10])

    def test_one_crafting_list_and_one_press_per_observed_change(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.crafting_entries.side_effect = [3.0, 0, 0, 1, 2]
        StoryActions.select_crafting_entry(ctx, "guest", 2)
        self.assertEqual(ctx.tap_key.call_args_list, [call("guest", DOWN_KEY)] * 2)
        self.assertEqual(ctx.crafting_entries.call_args_list.count(call("guest", "entryList.length")), 1)
        ctx.crafting_entries.side_effect = [2, "false"]
        with self.assertRaises(Inconclusive):
            StoryActions.select_crafting_entry(ctx, "guest", 1)
        self.assertEqual(ctx.tap_key.call_count, 2)

    def test_the_dagger_can_be_first_or_after_two_greyed_recipes(self):
        dagger = self.ENTRIES[2]
        others = [dict(entry, enabled=False) for entry in self.ENTRIES[:2]]
        for index in (0, 2):
            with self.subTest(index=index):
                self.ENTRIES = [*others[:index], dagger, *others[index:]]
                ctx = self.lesson()
                ctx.select_crafting_entry.assert_called_once_with("guest", index, count=3)

    def test_an_unreadable_dagger_flag_cannot_start_a_craft(self):
        self.ENTRIES = (*self.ENTRIES[:2], dict(self.ENTRIES[2], enabled="false"))
        with self.assertRaisesRegex(Inconclusive, "enabled flag"):
            self.lesson()

    def test_missing_category_stops_at_the_first_wrap(self):
        self.ENTRIES = (*self.ENTRIES[:2], dict(self.ENTRIES[2], filterFlag=4))
        with self.assertRaisesRegex(Inconclusive, "category"):
            self.lesson()

    def test_the_guest_finds_the_dagger_in_its_category_and_the_lesson_moves_on_once(self):
        ctx = self.lesson()
        self.assertEqual([c.args[1] for c in ctx.tap_key.call_args_list],
                         [forge.MENU_LEFT_KEY, DOWN_KEY, ACTIVATE_KEY, ACTIVATE_KEY])
        ctx.select_crafting_entry.assert_called_once_with("guest", 2, count=3)
        ctx.presses_box_button.assert_called_once_with("guest", CREATE_YES)
        ctx.leave_crafting_station.assert_called_once_with("guest", "forge")
        self.assertFalse(ctx.cleanup_errors)

    def test_a_wrong_owner_journal_or_second_story_fails(self):
        for changes, detail in ((dict(host_gain=1), "host gained 1"), (dict(record=0), "record gained 0"),
                                (dict(stage=10), "done"), (dict(guest=dict(fragments=1)), "guest fragments"),
                                (dict(guest=dict(stage=10, done=[10])), "stage host 20"),
                                (dict(stories=(1, 1)), "answered the craft.*guest fragments"),
                                (dict(stories=(2, 0)), "answered the craft.*host fragments")):
            with self.subTest(changes=changes), self.assertRaisesRegex(Failure, detail):
                self.lesson(**changes)

    def test_missing_materials_or_an_unreadable_record_prove_nothing(self):
        with self.assertRaisesRegex(Inconclusive, "greyed out"):
            self.lesson(enabled=False)
        with self.assertRaisesRegex(Inconclusive, "record|guest item"):
            self.lesson(record=None)

    def test_recipes_need_names_and_whole_flags(self):
        self.assertEqual(crafting.recipe(self.ENTRIES, "Iron Dagger"), 2)
        self.assertFalse(crafting.in_category(2.0, 1.0))
        for read in (lambda: crafting.recipe([dict(text=None)], "Iron Dagger"),
                     lambda: crafting.recipe(self.ENTRIES, "Steel Dagger"),
                     lambda: crafting.in_category(None, 1.0), lambda: crafting.in_category(1.5, 1.0),
                     lambda: crafting.makeable(None), lambda: crafting.makeable(2), lambda: crafting.makeable('false'),
                     lambda: crafting.forged(dict(host=0, guest=0, record=0), dict(host=0, guest=1, record=None))):
            with self.assertRaises(Missing):
                read()


class PartyDeeds(unittest.TestCase):
    """What one player does to a shrine, a relief, Vilkas or a dragon."""

    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])

    def test_each_shrine_blesses_only_the_player_who_prayed(self):
        ctx = self.ctx
        held = {"host": set(), "guest": set()}
        gives = {SHRINES[""][0]: SHRINES[""][1], SHRINES["client"][0]: SHRINES["client"][1]}
        ctx.blessings.side_effect = lambda who: held[who]
        ctx.activate_on.side_effect = lambda who, shrine: held[who].add(gives[shrine])
        run(ctx, "shrine-blesses-client")
        self.assertEqual([c.args[0] for c in ctx.activate_on.call_args_list], ["host", "guest"])
        self.assertIn(call("guest", "player.dispelallspells"), ctx.console_on.call_args_list)

        for each in held.values():
            each.clear()
        ctx.activate_on.side_effect = lambda who, shrine: [each.add(gives[shrine]) for each in held.values()]
        with self.assertRaisesRegex(Failure, "only their own blessing.*host.*guest"):
            run(ctx, "shrine-blesses-client")

    def trial(self, *done):
        ctx = self.ctx
        stages = iter([20, 10])
        ctx.quest_stage.side_effect = lambda *_: next(stages)
        ctx.host_npc_health.return_value = 100.0
        ctx.quest_snapshot.side_effect = [dict(done=list(row)) for row in done]
        run(ctx, "vilkas-counts-client-hits")

    def test_vilkas_counts_three_swings_and_passes_the_guest(self):
        self.trial([10], [10], [10], [10, 150])
        self.assertEqual(self.ctx.attack.call_args_list, [call("guest")] * 3)
        self.assertEqual(self.ctx.hit_lands.call_count, 3)
        self.ctx.release_host_npc.assert_called_once_with(VILKAS)

    def test_a_blow_blamed_on_someone_else_stops_the_trial(self):
        with self.assertRaisesRegex(Failure, "accepts the guest's hit.*110"):
            self.trial([10], [10, 110])
        self.assertEqual(self.ctx.attack.call_count, 2)
        self.assertTrue(quests.healed(99, 100))
        with self.assertRaises(Missing):
            quests.healed(None, 100)

    def relief(self, *, taker="guest", boxes=("guest",), shown=("host", "guest"), duplicate=False):
        ctx = self.ctx
        axes, state = {"host": 0, "guest": 0}, dict(used=False, open=False)
        ctx.item_count.side_effect = lambda who, holder, item: axes[who]
        ctx.player_command.side_effect = lambda *_: dict(count=axes["guest"])
        ctx.ref_enabled.side_effect = lambda who, ref: state["used"] and who in shown
        ctx.script_var.return_value = 0x14
        ctx.quest_stage.return_value = 10
        ctx.console_on.side_effect = lambda who, line: axes.update(guest=1) if "additem" in line else None
        ctx.game.side_effect = lambda who: Mock(read_status=lambda **_: dict(
            menus=["MessageBoxMenu"] if state["open"] and who in boxes else []))

        def use(who, door):
            state.update(used=True, open=True)
            axes[taker] -= 1

        def close(who):
            state.update(open=False)
            if duplicate:
                axes["host"] += 1

        ctx.activate_on.side_effect = use
        ctx.close_message_box.side_effect = close
        ctx.menus.return_value = []
        run(ctx, "relief-takes-client-relics")

    def test_the_relief_takes_the_axe_from_the_guest_and_asks_the_guest(self):
        self.relief()
        self.ctx.activate_on.assert_called_once()
        self.ctx.close_message_box.assert_called_once_with("guest")
        self.assertIn(call("guest", f"player.additem {VOLUNRUUD_AXE:08X} 1"), self.ctx.console_on.call_args_list)

    def test_a_relief_that_robs_hides_or_asks_the_host_fails(self):
        for changes, detail in ((dict(duplicate=True), "host still has no axe"),
                                (dict(taker="host"), "gave up the axe"), (dict(shown=("host",)), "guest"),
                                (dict(boxes=("host", "guest")), "host sees no box"), (dict(boxes=()), "sword is missing")):
            self.setUp()
            with self.subTest(changes=changes), self.assertRaisesRegex(Failure, detail):
                self.relief(**changes)

    def dragon(self, gains=(1, 1), stream=True, dies=True):
        ctx = self.ctx
        souls = {"host": 2, "guest": 0}
        body = dict(session_id=5, dead=False)
        ctx.client_on_host.return_value = 42
        ctx.copy_of.return_value = 99
        ctx.script_answer.return_value = {"form": 77}
        ctx.host_npc_state.return_value = body
        ctx.actor_snapshot.side_effect = lambda *_: {"state": {"dead": body["dead"]}}
        ctx.script_call.side_effect = lambda *_, **__: body.update(dead=dies)
        ctx.dragon_souls.side_effect = souls.__getitem__
        light = dict(shader=False, form=15, target=0x14, aim_target=99)

        def effects(who, request):
            if who == "host":
                for each, gain in zip(("host", "guest"), gains):
                    souls[each] = dict(host=2, guest=0)[each] + gain
            return dict(effects=[light] if who == "host" or stream else [])

        ctx.player_command.side_effect = effects
        with patch.object(dragon_souls, "script_frames", return_value=[]), \
                dragon_souls.grounded_dragon(ctx) as beast:
            beast.killed_by("guest")
            beast.expect_soul_for_both()

    def test_the_guests_dragon_gives_both_one_soul_and_shows_the_streams(self):
        self.dragon()
        self.ctx.script_call.assert_called_once_with("host", "Actor", "Kill", [{"form": 42}], on=77)
        self.assertEqual([c.args for c in self.ctx.place_before.call_args_list], [("host", 77, 400), ("guest", 99, 400)])
        for changes, detail in ((dict(gains=(1, 2)), "guest gained 2"), (dict(gains=(1, 0)), "guest gained 0"),
                                (dict(stream=False), "never showed.*no absorb stream")):
            self.setUp()
            with self.subTest(changes=changes), self.assertRaisesRegex(Failure, detail):
                self.dragon(**changes)

    def test_a_dragon_cannot_take_off_from_the_moment_it_appears(self):
        self.dragon()
        self.ctx.script_answer.assert_called_once_with(
            "host", "ObjectReference", "PlaceAtMe", [{"form": ENC_DRAGON}, 1, False, True], on=0x14)
        self.assertEqual([c.args[1] for c in self.ctx.console_on.call_args_list][:2],
                         ["0000004D.setallowflying 0", "0000004D.enable"])

    def test_a_dragon_that_was_not_placed_is_inconclusive(self):
        self.ctx.script_answer.return_value = None
        with self.assertRaisesRegex(Inconclusive, "PlaceAtMe placed no dragon"), dragon_souls.grounded_dragon(self.ctx):
            pass

    def test_a_dragon_that_never_dies_fails_at_its_death_and_is_cleared_away(self):
        with self.assertRaisesRegex(Failure, "the dragon dies.*4D dead False"):
            self.dragon(dies=False)
        self.ctx.place_before.assert_not_called()
        self.assertEqual(self.ctx.console_on.call_args.args[1], "0000004D.markfordelete")

    def test_the_recorded_barrow_and_letter_calls_keep_their_order(self):
        ctx = self.ctx
        run(ctx, "guest-reads-word-wall")
        self.assertEqual([c[0] for c in ctx.method_calls if c[0] != "game"], [
            "scene", "checkpoint", "place_before", "expect_word_wall_read", "retry", "place_before", "face",
            "expect_wall_waits", "place_before", "expect_word_wall_read", "retry", "place_before",
            "expect_word_wall_read", "unstage"])
        self.assertEqual([c.args for c in ctx.place_before.call_args_list], [
            ("guest", 461268, 150), ("guest", 461268, 290, 90), ("host", 461268, 220), ("host", 461268, 220)])
        ctx.expect_word_wall_read.assert_called_with(word=81442, enables=299959, seconds=15)

        ctx.reset_mock()
        run(ctx, "guest-pulls-lever-furniture")
        self.assertEqual([c.args for c in ctx.use_object_graphs.call_args_list],
                         [("client", "pillar_lever"), ("", "pillar_lever")])
        ctx.name_handle.assert_called_once_with("pillar_lever", dict(host=698563, guest=698563))

        ctx.console_on.side_effect = lambda who, _: ["GetStage >> 10.00"] if who in ("host", "") else ["GetStage >> 0.00"]
        with self.assertRaisesRegex(Failure, "FreeformRiverwood01 at stage 10"):
            run(ctx, "faendal-letter")
        ctx.talk.assert_called_once_with("", "faendal", ["problem with Sven", "hope", 0])


class PartyScripts(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        self.registry = Registry()
        register_flows(self.registry)

    def test_cutscene_gate_releases_guest_on_disconnect_and_restores_both(self):
        ctx = self.ctx
        taken, free = {"controls": cutscenes.CUTSCENE_CONTROLS}, {"controls": ALL_CONTROLS}
        ctx.screen.side_effect = [taken, taken, free, free, taken, taken, free, free, free]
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
            self.registry["player-stage-cutscene-reaches-party"].run(ctx)
        ctx.screen_marker.assert_called_once_with("host", "guest")
        self.assertEqual(ctx.screen.call_count, 1)
        self.assertFalse(story.moment(affected, True, ALL_CONTROLS, FADE_TO_BLACK_IMOD))
        self.assertTrue(story.shake({"shake": {"seconds": 0}}, True))

    def test_guest_fade_must_stay_local_through_chat_delivery(self):
        ctx = self.ctx
        ctx.screen_marker.return_value = dict(controls=ALL_CONTROLS, imods=[])
        ctx.player_record.return_value = {"name": "Ben"}
        ctx.chat.side_effect = lambda _: {"lines": [
            dict(speaker="Ben:", text=ctx.say.call_args.args[1], system=False, perished=False)]}
        clear = dict(controls=ALL_CONTROLS, imods=[])
        leaked = dict(controls=0xFFFFFF00, imods=[FADE_TO_BLACK_IMOD])
        ctx.screen.return_value = clear
        frames = iter((7, 7, 8))

        def status(*, live):
            self.assertTrue(live)
            self.assertTrue(ctx.chat.called)
            self.assertEqual(ctx.game.call_args, call("host"))
            n = next(frames)
            if n == 8:
                ctx.screen.return_value = leaked
            return {"frames": {"frames": n}}

        ctx.game.return_value.read_status.side_effect = status
        with self.assertRaisesRegex(Failure, "controls taken.*image modifiers"):
            cutscenes.expect_moment_stays_with(ctx, "guest")
        ctx.chat.assert_called_once_with("host")
        ctx.screen.assert_called_once_with("host")
        ctx.screen_marker.assert_not_called()

    def test_the_vision_ends_on_both_screens_while_the_shake_stays_with_the_host(self):
        still, shaking = {"shake": {"seconds": 0}}, {"shake": {"seconds": 0.5}}
        loop, outro = dict(imods=[cutscenes.MONK_LOOP_IMOD]), dict(imods=[cutscenes.MONK_OUTRO_IMOD])
        clear = [dict(imods=[])] * 2
        for faded, error in ((still, None), (shaking, "share the host's shake")):
            ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
            ctx.screen.side_effect = [still, still, shaking, dict(faded, imods=[FADE_TO_BLACK_IMOD]),
                                      *([loop, loop, outro, outro] if not error else []), *clear]
            with cutscenes.monks_scene(ctx) as vision:
                vision.host_shakes_own_camera()
                if error:
                    with self.assertRaisesRegex(Failure, error):
                        vision.expect_shake_stays_with_host()
                    continue
                vision.expect_shake_stays_with_host()
                vision.starts()
                vision.expect_vision_on_both_screens()
                vision.host_ends_it()
                vision.expect_ending_on_both_screens()
            self.assertEqual(ctx.cleanup_errors, [])

    def test_only_the_guest_is_knocked_down_and_gets_up_again(self):
        ctx = self.ctx
        ctx.client_on_host.return_value = 42
        down = dict(host=False, guest=False)
        knocked = ["guest"]

        def animation(_, __, ___, args):
            down.update({who: args[1] == "BleedOutStart" for who in knocked})

        ctx.script_call.side_effect = animation
        ctx.player_command.side_effect = lambda who, _: dict(values={"IsBleedingOut": down[who]}, missing=[])
        self.registry["story-animation-event-reaches-guest"].run(ctx)
        self.assertEqual([c.args[3][1] for c in ctx.script_call.call_args_list], ["BleedOutStart", "BleedOutStop"])
        knocked.append("host")
        with self.assertRaisesRegex(Failure, "host bleeding out"):
            self.registry["story-animation-event-reaches-guest"].run(ctx)
        self.assertEqual(down, dict(host=False, guest=False))
        ctx.player_command.side_effect = lambda *_: dict(values={"IsBleedingOut": False}, missing=["IsBleedingOut"])
        with self.assertRaisesRegex(Inconclusive, "IsBleedingOut"):
            cutscenes.bleeding(ctx)

    def test_shared_question_waits_for_the_real_call_even_after_both_movies_close(self):
        ctx = self.ctx
        clear = dict(open=False, waiting_for=None)
        question = dict(open=True, text="Accept?", buttons=[0, STONE_CANCEL], waiting_for=1)
        ctx.player_command.side_effect = [
            dict(player_id=1), clear, clear, dict(id=27), question, dict(question, waiting_for=None),
            clear, clear, dict(done=False, value=None), dict(done=True, value=STONE_CANCEL)]
        self.registry["story-box-host-answers"].run(ctx)
        ctx.presses_box_button.assert_called_once_with("host", STONE_CANCEL)
        self.assertEqual(ctx.player_command.call_args_list.count(
            call("host", {"cmd": "papyrus_result", "id": 27})), 2)
        self.assertTrue(story.answer(True, STONE_CANCEL))
        with self.assertRaises(Missing):
            story.questions_clear(dict(host=clear, guest={"open": False}))

    def ceremony(self, packages, places, scene=0x74791):
        """The wedding scene as each game's AI state shows it: (host, guest) packages by poll, places before and after."""
        ctx = self.ctx
        ctx.game.return_value.read_status.return_value = dict(session=dict(world_ready=True))
        polls = iter(packages)
        row = {}

        def snapshot(who):
            if who == "host":
                row.update(zip(("host", "guest"), next(polls)))
            return {"ai_state": {"scene": scene}, "ai": {"running_package": row[who]}}

        ctx.player_snapshot.side_effect = snapshot
        ctx.my_position.side_effect = [place for pair in places for place in pair]
        ctx.player_command.side_effect = lambda who, request: {} if request.get("arm") or request.get("stop") else journal(0)
        ctx.dialogue.return_value = {"shared": {"id": 0}}
        with patch.object(wedding.native_followers, "close"), patch.object(wedding.population, "fresh") as fresh, \
                patch.object(wedding.pickup, "connect") as connect, patch.object(wedding.population, "census"), \
                patch.object(wedding.native_followers, "pick_line") as vow:
            self.registry["greybeards-scene-casts-party"].run(ctx)
        fresh.assert_called_once_with(ctx, wedding.TEMPLE)
        connect.assert_called_once_with(ctx)
        vow.assert_called_once_with(ctx, "host", wedding.MARAMAL, wedding.I_DO)
        return ctx

    def test_the_wedding_scene_walks_both_players_and_lets_both_go(self):
        # 20261220-111212: cast at stage 10, both on FF7F0 from stage 20 (+14 s), both let go at stage 30 (+63 s).
        walk = wedding.ALTAR_WALK
        door, altar = ([-1356, 218, 64], [-1356, 218, 64]), ([-1469, 216, 64], [-1425, 209, 64])
        ctx = self.ceremony([(0, 0), (walk, 0), (walk, walk), (walk, walk), (0, walk), (0, 0)], [door, altar])
        flow = self.registry["greybeards-scene-casts-party"]
        self.assertEqual((flow.fixture, flow.cell, flow.save), ("loaded", "RiftenTempleofMara", ""))
        ctx.script_call.assert_called_once_with(
            "host", "Keyword", "SendStoryEvent", [None, {"form": wedding.YSOLDA}, None, 0, 0], on=wedding.WEDDING_STORY)
        ctx.script_answer.assert_called_once_with(
            "host", "Quest", "SetCurrentStageID", [wedding.EVERYONE_INSIDE], on=wedding.WEDDING)
        ctx.console_on.assert_not_called()
        # 20261221-192922: both entered at the altar and never walked; the walk starts from the door.
        self.assertEqual(ctx.put_player.call_args_list, [call("", wedding.DOOR), call("client", wedding.DOOR)])
        self.assertLess(ctx.method_calls.index(call.put_player("client", wedding.DOOR)),
                        ctx.method_calls.index(call.script_answer("host", "Quest", "SetCurrentStageID",
                                                                  [wedding.EVERYONE_INSIDE], on=wedding.WEDDING)))

    def test_a_wedding_scene_that_leaves_a_player_out_fails(self):
        walk = wedding.ALTAR_WALK
        door, altar = ([-1356, 218, 64], [-1356, 218, 64]), ([-1469, 216, 64], [-1425, 209, 64])
        with self.assertRaisesRegex(Failure, "scene casts the host's player"):
            self.ceremony([(0, 0)] * 4, [door, altar], scene=0)
        with self.assertRaisesRegex(Failure, "guest package 0, expected"):
            self.ceremony([(0, 0)] + [(walk, 0)] * 4, [door, altar])
        with self.assertRaisesRegex(Failure, "guest still runs package FF7F0"):
            self.ceremony([(0, 0), (walk, walk), (walk, walk)] + [(0, walk)] * 4, [door, altar])
        # The host walked; the guest's character stayed at the door.
        with self.assertRaisesRegex(Failure, "guest moved 0 units, expected 50 or more"):
            self.ceremony([(0, 0), (walk, walk), (walk, walk), (0, 0), (0, 0)], [door, (altar[0], door[1])])
        self.assertTrue(story.scene_packages(dict(host=1, guest=1), released=True))
        with self.assertRaises(Missing):
            story.scene_packages(dict(host=0, guest=None), released=True)

    def vision(self, *events, truncated=False):
        ctx = self.ctx
        flow = self.registry["elder-scroll-vision-reaches-party"]
        self.assertEqual(flow.save, "LateAfterElderKnowledge")
        ctx.my_position.side_effect = [[0, 0, 0], [0, 0, 1], [501, 0, 0], [650, 0, 0]]
        rpc = ctx.game("guest").rpc

        def exchange(request):
            self.assertEqual(request["cmd"], "exchanges")
            return dict(ok=True, world=1, host_id=1, player_id=2, local=dict(actor=8, life=1),
                        truncated=truncated and request["op"] == "read",
                        rows=[] if request["op"] == "begin" else list(events))

        rpc.side_effect = exchange
        try:
            flow.run(ctx)
        finally:
            ctx.console_on.assert_called_once_with("host", "setstage MQ206 20")
            ops = [c.args[0]["op"] for c in rpc.call_args_list]
            self.assertEqual((ops[0], ops[-1]), ("begin", "end"))
            self.assertIn("read", ops)

    def test_guest_arrives_on_the_hosts_settled_vision_trip(self):
        trip = dict(type="NotifyPartyTravel", trip=77, number=1, leader=1)
        target = dict(space=0, cell=42)
        self.vision(dict(trip, order="Story"), dict(trip, order="Settle", target=target),
                    dict(type="PartyTravelRequest", event="Arrived", trip=77, number=1,
                         target=target, body=dict(actor=8, life=1)))

    def test_saved_vision_rejects_a_mirrored_move_that_led_the_party(self):
        with self.assertRaisesRegex(Failure, "guest tried to lead.*77") as caught:
            self.vision(dict(type="PartyTravelRequest", event="Story", trip=77))
        self.assertEqual(caught.exception.verdict, "FAIL")

    def test_lost_start_of_the_vision_cannot_prove_the_guest_followed(self):
        with self.assertRaisesRegex(Inconclusive, "start of the capture"):
            self.vision(truncated=True)

    def test_vision_requires_real_displacement_and_a_shared_destination(self):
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

    def test_cure_removes_the_ability_and_flag_and_restores_the_original_race(self):
        abilities = personal_scripts.ABILITIES
        mortal = dict(race=4, vampire_stage=0, player_is_vampire=0, spells=[])
        self.assertFalse(story.vampire(mortal, 0, abilities, 4))
        for wrong in (dict(race=5), dict(vampire_stage=1), dict(player_is_vampire=1), dict(spells=[abilities[0]])):
            with self.subTest(change=wrong):
                self.assertTrue(story.vampire(mortal | wrong, 0, abilities, 4))
        with self.assertRaises(Missing):
            story.vampire(dict(mortal, spells=None), 0, abilities, 4)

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


class Payments(unittest.TestCase):
    def test_odd_price_shortfall_and_empty_purses(self):
        for price, host, guest, remaining in (
            (11, 8, 7, (3, 2)), (11, 1, 12, (0, 3)), (11, 12, 1, (3, 0)),
            (11, 1, 1, (0, 0)), (1, 1, 5, (1, 5)), (0, 0, 0, (0, 0)),
        ):
            with self.subTest(price=price, host=host, guest=guest):
                before = {"": host, "client": guest}
                self.assertEqual(after_payment(before, price), {"": remaining[0], "client": remaining[1]})
                self.assertEqual(before, {"": host, "client": guest})

    def test_guest_record_and_owners_are_independent(self):
        ctx = Mock()
        ctx.item_count.side_effect = [10, 20]
        ctx.player_command.return_value = {"count": 20}
        before = StoryActions.carried_gold(ctx)
        ctx.player_command.assert_called_once_with("host", {"cmd": "guest_item_count", "item": GOLD})
        ctx.player_copy.assert_not_called()
        self.assertFalse(balances(before, {"": 10, "client": 20}))
        paid = after_payment({"": 10, "client": 20}, 10)
        self.assertFalse(balances(dict(host=5, guest=15, record=15), paid))
        self.assertTrue(balances(before, paid))
        self.assertTrue(balances(dict(host=10, guest=10, record=10), paid))
        self.assertTrue(balances(dict(host=5, guest=15, record=20), paid))
        self.assertTrue(balances(dict(host=10, guest=15), paid))
        with self.assertRaises(Missing):
            balances(dict(host=5, guest=15), paid)
        with self.assertRaises(Missing):
            after_payment({"": 3, "client": False}, 10)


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

    def test_party_gold_waits_for_the_guests_record_of_its_purse(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        good = dict(host=0, guest=2, record=2)
        ctx.carried_gold.return_value = good
        self.assertEqual(StoryActions.player_golds(ctx), {"": 0, "client": 2})
        ctx.carried_gold.side_effect = [good | {"record": 0}] * 3
        with self.assertRaisesRegex(Failure, "guest record"):
            StoryActions.wait_golds(ctx, "pay", {"": 1, "client": 2})
        self.assertEqual(ctx.carried_gold.call_count, 4)

    def purses(self, *, shared=False, lost_record=False):
        """Two purses that follow each game's console. Only the host's record knows the guest's on the host."""
        ctx = Mock(wait_for=wait, failure=Failure)
        gold = {"": 140, "client": 200}

        def console(who, line):
            _, _, count = line.split()
            change = int(count) if "additem" in line else -int(count)
            for owner in gold if shared and change > 0 else (who,):
                gold[owner] += change

        ctx.console_on.side_effect = console
        ctx.item_count.side_effect = lambda who, holder, item: gold[who]
        ctx.carried_gold.side_effect = lambda: dict(host=gold[""], guest=gold["client"],
                                                    record=200 if lost_record else gold["client"])
        ctx.wait_golds.side_effect = lambda *args: StoryActions.wait_golds(ctx, *args)
        ctx.set_golds.side_effect = lambda golds: StoryActions.set_golds(ctx, golds)
        return ctx, gold

    def test_each_games_console_fills_only_its_own_purse(self):
        ctx, gold = self.purses()
        StoryActions.set_party_gold(ctx, 500)
        self.assertEqual(gold, {"": 500, "client": 500})
        self.assertEqual(ctx.console_on.call_args_list, [
            call("", "player.removeitem f 140"), call("client", "player.removeitem f 200"),
            call("", "player.additem f 500"), call("client", "player.additem f 500")])
        StoryActions.set_golds(ctx, {"": 0, "client": 20})
        self.assertEqual(gold, {"": 0, "client": 20})
        self.assertEqual(ctx.console_on.call_args_list[4:], [
            call("", "player.removeitem f 500"), call("client", "player.removeitem f 500"),
            call("client", "player.additem f 20")])

    def test_console_gold_that_reaches_the_other_player_fails_the_setup(self):
        ctx, _ = self.purses(shared=True)
        with self.assertRaisesRegex(Failure, "carries its own gold.*host purse.*guest purse"):
            StoryActions.set_party_gold(ctx, 500)

    def test_no_gold_is_added_before_the_hosts_record_shows_an_empty_purse(self):
        ctx, _ = self.purses(lost_record=True)
        with self.assertRaisesRegex(Failure, "purse is empty.*guest record"):
            StoryActions.set_party_gold(ctx, 500)
        self.assertNotIn("additem", str(ctx.console_on.call_args_list))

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
