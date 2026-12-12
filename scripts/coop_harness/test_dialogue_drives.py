"""The guest owns its row index. Only the host owns the answer and the waiting script."""
import unittest
from unittest.mock import Mock, call

from .game import WRITES_WITH
from .scenarios import dialogue_witness as witness, native_followers, story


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
