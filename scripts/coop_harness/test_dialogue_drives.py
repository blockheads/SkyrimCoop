"""The guest owns its row index. Only the host owns the answer and the waiting script."""
import unittest
from unittest.mock import Mock, call

from .actions.together import TogetherActions
from .game import WRITES_WITH
from .common import CLAW_FOUND_LINES, CLAW_TOPIC, GOLDEN_CLAW, LUCAN, NO_CLAW_LINE
from .scenarios import dialogue, dialogue_regression as mouse, dialogue_witness as witness, native_followers, story


def once(description, check, timeout, **kwargs):
    result = check()
    if not result:
        raise AssertionError(description)
    return result


class GuestChoice(unittest.TestCase):
    def setUp(self):
        turn = dict(id=8, step=2, participants=[6], target=6)
        row = dict(topic=native_followers.RECRUIT, info=91, text="Follow me")
        self.host = dict(shared=turn, menu=False, open=True, speaker=71, options=[row])
        self.guest = dict(shared=turn, menu=True, speaker=72, speaker_talking=False,
                          swf=dict(state=1, allow_progress=1), options=[dict(row, topic=90), row])

    def test_only_a_ready_guest_at_the_same_turn_can_vote(self):
        for change in (dict(menu=False), dict(speaker=71), dict(speaker_talking=True),
                       dict(swf=dict(state=1, allow_progress=0)), dict(swf=dict(state=0, allow_progress=1)),
                       dict(shared=dict(self.guest["shared"], step=1)), dict(options=[])):
            with self.subTest(change=change):
                self.assertIsNone(witness.recruit_choice(self.host, dict(self.guest, **change), 71, 72, 6))
        self.assertIsNone(witness.recruit_choice(dict(self.host, menu=True), self.guest, 71, 72, 6))
        self.assertIsNone(witness.recruit_choice(self.host, self.guest, 71, 72, 1))

    def test_one_click_uses_guest_index_then_needs_the_guests_answer_and_alias(self):
        ctx = Mock(wait_for=once)
        accepted = dict(self.host, current_info=91, shared=dict(self.host["shared"], step=3))
        ctx.dialogue.side_effect = [self.host, self.guest, accepted]
        follower = dict(ready=True, member=True, leader=4006)
        ctx.player_command.side_effect = [dict(player_id=6, player={"has_3d": True}), dict(requested=True),
                                         dict(follower, human=71, teammate=True), dict(follower, player=4006)]
        witness.guest_recruits(ctx, 71, 72)
        self.assertEqual(ctx.player_command.call_args_list, [
            call("guest", {"cmd": "status"}), call("guest", {"cmd": "dialogue_pick", "index": 1}),
            call("host", {"cmd": "follower_status", "actor": 71}),
            call("guest", {"cmd": "follower_status", "actor": 72})])
        for change in (dict(step=2), dict(target=1), dict(id=9)):
            wrong = dict(accepted, shared=dict(accepted["shared"], **change))
            self.assertFalse(witness.says_guest_line(wrong, self.guest["shared"], 71, 6, 91))
        self.assertFalse(witness.says_guest_line(accepted, self.guest["shared"], 71, 6, 90))


class CompetingClicks(unittest.TestCase):
    def test_the_picker_info_and_single_step_must_match(self):
        before = dict(id=92, step=2)
        wanted = {1: dict(topic=40, info=42, text="News?"), 8: dict(topic=40, info=48, text="A coin [Sam]")}
        turn = dict(id=92, step=3, target=8, picked="A coin")
        host = dict(shared=turn, current_info=48)
        self.assertEqual(mouse.winning_pick(host, before, wanted),
                         dict(player=8, topic=40, info=48, text="A coin"))
        for change in (dict(id=91), dict(step=4), dict(step=2), dict(target=1), dict(picked="News?")):
            self.assertIsNone(mouse.winning_pick(dict(host, shared=dict(turn, **change)), before, wanted))
        self.assertIsNone(mouse.winning_pick(dict(host, current_info=42), before, wanted))

    def test_a_refused_click_must_restore_both_original_lists(self):
        turn = dict(id=90, step=3, list=5)
        row = dict(shared=turn, speaker_talking=False, swf=dict(state=1, allow_progress=1),
                   menu=True, options=[dict(info=42)])
        ctx = Mock()
        for change in (dict(menu=False), dict(options=[]), dict(shared=dict(turn, list=6)),
                       dict(shared=dict(turn, step=4)), dict(swf=dict(state=2, allow_progress=1))):
            ctx.dialogue.side_effect = [row, dict(row, **change)]
            self.assertFalse(mouse.restored(ctx, turn, 0))
        ctx.dialogue.side_effect = [row, row]
        self.assertTrue(mouse.restored(ctx, turn, 0))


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
        dialogue.expect_claw_lines(ctx, "guest")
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
                dialogue.expect_claw_lines(ctx, "guest")


class ScriptQuestion(unittest.TestCase):
    def test_requires_two_matching_movies_and_one_host_wait(self):
        host = dict(open=True, text="Take the sign?", buttons=[0, 1], waiting_for=1)
        guest = dict(host, waiting_for=None)
        self.assertTrue(story.same_stone_question(host, guest, 1))
        for change in (dict(open=False), dict(text="Other box"), dict(buttons=[0]), dict(waiting_for=1)):
            self.assertFalse(story.same_stone_question(host, dict(guest, **change), 1))
        for waiting in (None, True, 2):
            self.assertFalse(story.same_stone_question(dict(host, waiting_for=waiting), guest, 1))

    def test_closed_boxes_do_not_prove_which_button_the_script_received(self):
        ctx = Mock(wait_for=once, failure=AssertionError)
        clear = dict(open=False, waiting_for=None)
        host = dict(open=True, text="Take the sign?", buttons=[0, 1], waiting_for=1)
        ctx.player_command.side_effect = [dict(player_id=1), clear, clear, dict(id=27), host,
                                         dict(host, waiting_for=None), clear, clear, dict(done=True, value=-1)]
        with self.assertRaisesRegex(AssertionError, "expected Cancel"):
            story.scenario_story_box_host_answers(ctx)
        ctx.presses_box_button.assert_called_once_with("host", 1)
        ctx.player_command.assert_called_with("host", {"cmd": "papyrus_result", "id": 27})

    def test_resetting_a_said_line_is_a_write(self):
        self.assertEqual(WRITES_WITH["info_said"], "said")
