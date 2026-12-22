"""The guest owns its row index. Only the host owns the answer and the waiting script."""
import unittest
from contextlib import contextmanager
from unittest.mock import Mock, call, create_autospec, patch

from .actions.together import TogetherActions
from .game import WRITES_WITH
from .common import CLAW_FOUND_LINES, CLAW_TOPIC, GOLDEN_CLAW, LUCAN, NO_CLAW_LINE
from .actions import alms, claw_talk, forced_greetings, lessons, native_followers, spoken_lines, talks
from .checks import Missing
from .checks import story
from .scenarios.dialogue import (
    copy_ends_voice_line, dialogue_competing_picks_recover, dialogue_npc_starts, dialogue_options_are_the_hosts,
    dialogue_options_are_the_partys, dialogue_picker_gets_speech_experience, dialogue_question_answered_by_who_can,
    dialogue_said_once_line, dialogue_witness)
from .scenarios.world import story_box_host_answers
from .actions.dialogue_witness import Witnessed
from .checks import dialogue as rules


def once(description, check, timeout, **kwargs):
    result = check()
    if not result:
        raise AssertionError(description)
    return result


def speaker(kind):
    """An NPC and its two talkers with their real methods and arguments, which do nothing."""
    npc = create_autospec(kind, instance=True)
    npc.host, npc.guest = (create_autospec(talks.Talker, instance=True) for _ in range(2))
    return npc


@contextmanager
def meets(module, opener, people):
    @contextmanager
    def stage(*_, **__):
        yield people

    with patch.object(module, opener, stage):
        yield


def recorded(npc):
    """The calls on an NPC and its talkers, in order."""
    calls = Mock()
    for name in ("host", "guest"):
        calls.attach_mock(getattr(npc, name), name)
    calls.attach_mock(npc, "npc")
    return calls


def names(calls):
    return [name for name, _, _ in calls.mock_calls if "()" not in name]


class Stories(unittest.TestCase):
    """The scenarios call methods that exist, with arguments they take."""

    def test_the_guest_and_the_host_leave_lydia_by_their_own_tab(self):
        lydia = speaker(Witnessed)
        calls = recorded(lydia)
        with meets(dialogue_witness, "lydia_in_riverwood", lydia):
            dialogue_witness.run(Mock())
        told = names(calls)
        self.assertEqual([name for name in told if name.endswith(("presses_tab", "leaves"))],
                         ["host.presses_tab", "guest.presses_tab", "guest.leaves"])
        self.assertEqual(told.count("npc.expect_guest_out"), 2)
        self.assertEqual(lydia.guest_picks.call_args_list, [
            call(topic) for topic in (native_followers.RECRUIT, native_followers.WAIT, native_followers.FOLLOW)])
        # The host walked off before the recruitment, and she only offers it with both players near.
        self.assertLess(told.index("host.stands_beside"), told.index("guest.talks"))

    def test_the_coin_is_paid_once_after_both_lists_settle(self):
        brenuin = speaker(alms.Beggar)
        coin, other = object(), object()
        brenuin.expect_coin_and_another_line.return_value = coin, other
        calls = recorded(brenuin)
        with meets(dialogue_competing_picks_recover, "beggar", brenuin):
            dialogue_competing_picks_recover.run(Mock())
        brenuin.players_click_together.assert_called_once_with(host=other, guest=coin)
        told = names(calls)
        self.assertLess(told.index("npc.expect_recovered"), told.index("npc.expect_paid_once"))
        with meets(dialogue_options_are_the_hosts, "beggar", brenuin):
            dialogue_options_are_the_hosts.run(Mock())
        self.assertEqual(brenuin.party_carries.call_args_list, [call(10), call(10), call(0)])

    def test_lydia_interrupts_hulda_and_then_greets_again(self):
        lydia, hulda = speaker(forced_greetings.Greeter), speaker(talks.Speaker)
        second = lydia.expect_new_conversation.return_value
        with meets(dialogue_npc_starts, "lydia_and_hulda", (lydia, hulda)):
            dialogue_npc_starts.run(Mock())
        self.assertEqual(lydia.expect_new_conversation.call_args_list,
                         [call(), call(after=hulda.step.return_value), call(after=second)])

    def test_a_refused_line_is_tried_before_its_own_player_picks_it(self):
        onmund, lucan = speaker(spoken_lines.Apprentice), speaker(claw_talk.ClawOwner)
        lucan.expect_both_answers.return_value = found, empty_handed = 71, NO_CLAW_LINE
        module = dialogue_question_answered_by_who_can
        with meets(module, "onmund_and_a_breton_guest", onmund), meets(module, "lucan_awaits_claw", lucan):
            module.run(Mock())
        onmund.expect_refused.assert_called_once_with(onmund.host)
        lucan.expect_refused.assert_called_once_with(lucan.guest)
        lucan.guest.clicks.assert_called_once_with(empty_handed)
        lucan.guest.clicks_and_says.assert_called_once_with(found)
        lucan.guest.sweeps_mouse.assert_called_once_with(last=empty_handed)
        with meets(dialogue_options_are_the_partys, "lucan_awaits_claw", lucan):
            dialogue_options_are_the_partys.run(Mock())
        lucan.expect_says.assert_called_once_with(found)

    def test_lessons_said_once_lines_and_the_greeting(self):
        module = dialogue_picker_gets_speech_experience
        ungrien, amren = speaker(lessons.Persuaded), speaker(lessons.Trainer)
        with meets(module, "ungrien_to_persuade", (ungrien, ungrien.guest, ungrien.host)), \
                meets(module, "amren_the_trainer", amren):
            module.run(Mock())
        self.assertEqual(amren.guest_asks_for_training.call_count, 2)
        amren.guest_buys_lesson.assert_called_once_with()
        hulda, brenuin = speaker(spoken_lines.Innkeeper), speaker(alms.Beggar)
        with meets(dialogue_said_once_line, "hulda_on_the_college", hulda), \
                meets(dialogue_said_once_line, "beggar", brenuin):
            dialogue_said_once_line.run(Mock())
        hulda.expect_other_college_line.assert_called_once_with(hulda.guest_asks_about_college.return_value)
        lydia = speaker(talks.Speaker)
        with meets(copy_ends_voice_line, "speaker", lydia):
            copy_ends_voice_line.run(Mock())
        lydia.expect_line_ends.assert_called_once_with()


class GuestChoice(unittest.TestCase):
    def setUp(self):
        turn = dict(id=8, step=2, list=2, participants=[6], target=6)
        row = dict(topic=native_followers.RECRUIT, info=91, text="Follow me")
        self.host = dict(shared=turn, menu=False, open=True, speaker=71, speaker_talking=False, current_info=0, options=[row])
        self.guest = dict(shared=turn, menu=True, speaker=72, speaker_talking=False,
                          swf=dict(state=1, allow_progress=1), options=[dict(row, topic=90), row])
        for state in (self.host, self.guest):
            state["choices"] = [dict(topic=native_followers.RECRUIT, info=91, eligible=[1, 6])]

    def problems(self, host, guest, visitor=6):
        return rules.guest_choice(dict(host=host, guest=guest), 71, 72, visitor, native_followers.RECRUIT)

    def test_only_a_ready_guest_at_the_same_turn_can_vote(self):
        self.assertFalse(self.problems(self.host, self.guest))
        for change in (dict(menu=False), dict(speaker=71), dict(speaker_talking=True),
                       dict(swf=dict(state=1, allow_progress=0)), dict(swf=dict(state=0, allow_progress=1)),
                       dict(shared=dict(self.guest["shared"], step=1)), dict(options=[])):
            with self.subTest(change=change):
                self.assertTrue(self.problems(self.host, dict(self.guest, **change)))
        self.assertTrue(self.problems(dict(self.host, menu=True), self.guest))
        self.assertTrue(self.problems(self.host, self.guest, visitor=1))

    def test_the_guest_waits_for_the_list_the_greeting_ends_with(self):
        # 20261220-115201: pressed on list 1 while the host's greeting E1561 still ran, refused on list 2 (dialogue R5).
        early = dict(self.host, current_info=0xE1561, speaker_talking=True)
        self.assertIn("host's line", " ".join(self.problems(early, self.guest)))
        self.assertTrue(self.problems(dict(self.host, speaker_talking=True), self.guest))

    def test_each_game_must_offer_the_same_info_to_the_guest(self):
        choice = self.host["choices"][0]
        for offered in ([], [choice, choice], [dict(choice, info=92)], [dict(choice, eligible=[1])]):
            with self.subTest(choices=offered):
                self.assertTrue(self.problems(dict(self.host, choices=offered), self.guest))
                self.assertTrue(self.problems(self.host, dict(self.guest, choices=offered)))
        for unreadable in (None, [dict(choice, eligible=["6"])]):
            with self.assertRaises(Missing):
                self.problems(dict(self.host, choices=unreadable), self.guest)

    def test_one_key_press_then_needs_the_guests_answer_and_the_follower_slot(self):
        ctx = Mock(wait_for=once, failure=AssertionError)
        ctx.session_players.return_value = {"Rin": False}
        accepted = dict(self.host, current_info=91, shared=dict(self.host["shared"], step=3))
        follower = dict(ready=True, member=True, leader=4006)
        lines = dict(ok=True, topic_flags=0, lines=[dict(info=91, flags=0, said_once=False, reset=0, said_recently=False, passes=True)])
        ctx.player_command.side_effect = [dict(player_id=6), lines, dict(follower, human=71, teammate=True),
                                         dict(follower, player=4006)]
        ctx.other_player.return_value = 4006
        lydia = Witnessed(ctx, dict(form=71, subject=120, position=[0, 0, 0]), 72)
        ctx.dialogue.side_effect = [self.host, self.guest, accepted]
        lydia.guest_picks(native_followers.RECRUIT)
        ctx.pick_line_with_keys.assert_called_once_with("guest", 1, state=self.guest)
        lydia.expect_follows_guest()
        self.assertEqual(ctx.player_command.call_args_list, [
            call("guest", {"cmd": "status"}),
            call("", dict(cmd="judged_line", topic=native_followers.RECRUIT, speaker=71, player=4006, lines=True)),
            call("host", {"cmd": "follower_status", "actor": 71}),
            call("guest", {"cmd": "follower_status", "actor": 72})])
        for change in (dict(step=2), dict(target=1), dict(id=9)):
            wrong = dict(accepted, shared=dict(accepted["shared"], **change))
            self.assertTrue(rules.guest_line(wrong, self.guest["shared"], 71, 6, [91]))
        self.assertTrue(rules.guest_line(accepted, self.guest["shared"], 71, 6, [90]))


class GuestOwnLine(unittest.TestCase):
    """The picker says its own roll of the row's topic (E7, dc4d621a2's random-lines case)."""

    @staticmethod
    def topic(*lines, cycle=0):
        return dict(topic_flags=cycle, lines=[dict(info=info, flags=flags, said_once=False, reset=0, said_recently=False,
                                                   passes=passes) for info, flags, passes in lines])

    def test_a_topic_with_one_passing_line_gives_that_line(self):
        self.assertEqual(rules.rolls(self.topic((5, 0, False), (6, 0, True), (7, 0, True))), [6])
        self.assertEqual(rules.rolls(self.topic((5, 0, False))), [])

    def test_a_random_topic_draws_among_its_passing_random_lines_until_a_stop(self):
        R, END = rules.RANDOM, rules.RANDOM_END
        self.assertEqual(rules.rolls(self.topic((5, R, True), (6, R, False), (7, R, True), (8, 0, True))), [5, 7])
        self.assertEqual(rules.rolls(self.topic((5, R, True), (6, R | END, True), (7, R, True))), [5, 6])
        said = R | rules.SAID_IN_CYCLE
        self.assertEqual(rules.rolls(self.topic((5, said, True), (6, R, True), cycle=1)), [6])
        self.assertEqual(rules.rolls(self.topic((5, said, True), cycle=1)), [5])
        self.assertEqual(rules.rolls(self.topic((5, said, True), (6, R, True))), [5, 6])
        recent = self.topic((5, R, True), (6, R, True))
        recent["lines"][0].update(reset=24, said_recently=True)
        self.assertEqual(rules.rolls(recent), [6])
        recent["lines"][0]["said_recently"] = False
        self.assertEqual(rules.rolls(recent), [5, 6])
        recent["lines"][0]["reset"] = 0
        recent["lines"][0]["said_recently"] = True
        self.assertEqual(rules.rolls(recent), [5, 6])
        del recent["lines"][0]["said_recently"]
        recent["lines"][0]["reset"] = 24
        with self.assertRaises(Missing):
            rules.rolls(recent)

    def test_the_guest_says_its_own_roll_not_the_row_s_listed_line(self):
        # Wait here. (75084): the row lists the host's roll 3015D47, the guest's own is 5C83B.
        turn = dict(id=8, step=2, participants=[6], target=6)
        spoken = dict(menu=False, speaker=71, speaker_talking=True, current_info=0x5C83B,
                      shared=dict(turn, step=3))
        both = rules.rolls(self.topic((0x5C83B, rules.RANDOM, True), (0x3015D47, rules.RANDOM, True)))
        self.assertFalse(rules.guest_line(spoken, turn, 71, 6, both))
        self.assertTrue(rules.guest_line(spoken, turn, 71, 6, [0x3015D47]))  # the old, listed-INFO expectation
        self.assertTrue(rules.guest_line(dict(spoken, current_info=0x5C83C), turn, 71, 6, both))


class CompetingClicks(unittest.TestCase):
    def test_the_picker_info_and_single_step_must_match(self):
        before = dict(id=92, step=2)
        wanted = {1: dict(topic=40, info=42, text="News?"), 8: dict(topic=40, info=48, text="A coin [Sam]")}
        turn = dict(id=92, step=3, target=8, picked="A coin")
        host = dict(shared=turn, current_info=48)
        self.assertFalse(rules.winning(host, before, wanted))
        for change in (dict(id=91), dict(step=4), dict(step=2), dict(target=1), dict(picked="News?")):
            self.assertTrue(rules.winning(dict(host, shared=dict(turn, **change)), before, wanted))
        self.assertTrue(rules.winning(dict(host, current_info=42), before, wanted))

    def test_a_refused_click_must_restore_both_original_lists(self):
        turn = dict(id=90, step=3, list=5)
        row = dict(shared=turn, speaker_talking=False, swf=dict(state=1, allow_progress=1),
                   menu=True, options=[dict(info=42)])
        for change in (dict(menu=False), dict(options=[]), dict(shared=dict(turn, list=6)),
                       dict(shared=dict(turn, step=4)), dict(swf=dict(state=2, allow_progress=1))):
            self.assertTrue(rules.restored(dict(host=row, guest=dict(row, **change)), turn, 0))
        self.assertFalse(rules.restored(dict(host=row, guest=row), turn, 0))


class RecordedPress(unittest.TestCase):
    def test_background_host_counts_the_answer_once_and_detects_a_missed_second_pick(self):
        ctx = Mock(failure=AssertionError)
        turn = dict(id=91, step=1, list=2, picked="", target=6)
        host = dict(menu=False, shared=turn, current_info=0)
        menu = dict(menu=True, shared=turn, options=[dict(topic=70, info=71)])
        speaking = dict(host, current_info=71, shared=dict(turn, step=2, picked="News?"))
        next_menu = dict(host, shared=dict(turn, step=2, list=4))
        late = dict(host, shared=dict(turn, step=3, list=6))
        ctx.dialogue.side_effect = [host, menu, host, speaking, speaking, next_menu, late]
        TogetherActions.dialogue_mark(ctx)
        self.assertEqual(TogetherActions.lines_said(ctx), [])
        for _ in range(3):
            self.assertEqual(TogetherActions.lines_said(ctx), [dict(player=6, topic=70, info=71)])
        with self.assertRaisesRegex(AssertionError, "Missed"):
            TogetherActions.lines_said(ctx)


class JudgedLine(unittest.TestCase):
    def test_counts_are_local_but_the_host_judges_each_character(self):
        ctx = Mock(wait_for=once)
        ctx.client_on_host.return_value = 301
        ctx.item_count.side_effect = [0, 1]
        ctx.judged_line.side_effect = [NO_CLAW_LINE, next(iter(CLAW_FOUND_LINES))]
        claw_talk.expect_claw_lines(ctx, "guest")
        self.assertEqual(ctx.item_count.call_args_list,
                         [call("host", 0x14, GOLDEN_CLAW), call("guest", 0x14, GOLDEN_CLAW)])
        self.assertEqual(ctx.judged_line.call_args_list,
                         [call("host", CLAW_TOPIC, LUCAN, 0x14), call("host", CLAW_TOPIC, LUCAN, 301)])

    def test_missing_or_wrong_info_does_not_prove_the_guest_has_a_turn_in(self):
        for line in (0, NO_CLAW_LINE, 123):
            ctx = Mock(wait_for=once)
            ctx.item_count.side_effect = [0, 1]
            ctx.judged_line.side_effect = [NO_CLAW_LINE, line]
            with self.assertRaisesRegex(AssertionError, "claw holder"):
                claw_talk.expect_claw_lines(ctx, "guest")


class ScriptQuestion(unittest.TestCase):
    def test_requires_two_matching_movies_and_one_host_wait(self):
        host = dict(open=True, text="Take the sign?", buttons=[0, 1], waiting_for=1)
        guest = dict(host, waiting_for=None)
        self.assertFalse(story.stone_question(dict(host=host, guest=guest), 1, 1))
        for change in (dict(open=False), dict(text="Other box"), dict(buttons=[0]), dict(waiting_for=1)):
            self.assertTrue(story.stone_question(dict(host=host, guest=dict(guest, **change)), 1, 1))
        for waiting in (None, True, 2):
            self.assertTrue(story.stone_question(dict(host=dict(host, waiting_for=waiting), guest=guest), 1, 1))

    def test_closed_boxes_do_not_prove_which_button_the_script_received(self):
        ctx = Mock(wait_for=once, failure=AssertionError)
        clear = dict(open=False, waiting_for=None)
        host = dict(open=True, text="Take the sign?", buttons=[0, 1], waiting_for=1)
        ctx.player_command.side_effect = [dict(player_id=1), clear, clear, dict(id=27), host,
                                         dict(host, waiting_for=None), clear, clear, dict(done=True, value=-1)]
        with self.assertRaisesRegex(AssertionError, "expected Cancel"):
            story_box_host_answers.run(ctx)
        ctx.presses_box_button.assert_called_once_with("host", 1)
        ctx.player_command.assert_called_with("host", {"cmd": "papyrus_result", "id": 27})

    def test_resetting_a_said_line_is_a_write(self):
        self.assertEqual(WRITES_WITH["info_said"], "said")


class PickLine(unittest.TestCase):
    TOPIC = native_followers.RECRUIT

    def menu(self, progress):
        option = dict(topic=self.TOPIC, info=91, text="Follow me")
        return dict(speaker=7, menu=True, speaker_talking=False, options=[option],
                    swf=dict(state=1, allow_progress=progress, cursor=self.TOPIC, cursor_index=0))

    def pick(self, progress):
        ctx = Mock()
        ctx.dialogue.side_effect = [self.menu(value) for value in progress]

        def wait_for(description, agrees, seconds, explain):
            # One read a second, as many as `seconds` allows.
            if not any(agrees() for _ in range(seconds + 1)):
                raise AssertionError(f"{description}: {explain()}")
        ctx.wait_for.side_effect = wait_for
        native_followers.pick_line(ctx, "guest", 7, self.TOPIC)
        return ctx

    def test_the_pick_waits_while_the_menu_rebuilds_its_list(self):
        # native-followers 20261221-184707: the guest's list rebuilt as the highlight reached the topic.
        ctx = self.pick([1, 0, 0, 1])
        ctx.tap_key.assert_called_once_with("guest", native_followers.ACTIVATE_KEY)

    def test_a_menu_that_never_takes_the_pick_fails(self):
        with self.assertRaisesRegex(AssertionError, "confirms topic B0EE6: allow progress 0"):
            self.pick([1] + [0] * 10)
