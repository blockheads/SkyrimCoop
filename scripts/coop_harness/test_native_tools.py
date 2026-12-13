"""Command notices and spawn counts from the two games' observations."""
import unittest
from unittest.mock import Mock

from .common import UP_KEY
from .scenarios import native_tools


class NativeTools(unittest.TestCase):
    def test_release_even_when_opening_chat_fails(self):
        ctx = Mock()
        ctx.open_chat.side_effect = TimeoutError
        with self.assertRaises(TimeoutError):
            native_tools.release_in_chat(ctx, "guest")
        self.assertEqual([call.args for call in ctx.key.call_args_list],
                         [("guest", UP_KEY, True), ("guest", UP_KEY, False)])

    def test_a_player_who_resumes_walking_after_escape_fails_the_chat_check(self):
        ctx = Mock(failure=AssertionError)
        ctx.player_rests.side_effect = [(0, 0, 0), (9, 0, 0), (18, 0, 0)]
        ctx.my_position.return_value = (8, 0, 0)
        ctx.wait_for.side_effect = lambda label, check, timeout: self.assertTrue(check(), label)
        ctx.chat.side_effect = [{"draft": "wow"}, {"open": False}]
        with self.assertRaisesRegex(AssertionError, "still moving"):
            native_tools.release_in_chat(ctx, "guest")

    def test_both_players_must_see_one_named_system_line(self):
        ctx = Mock()
        ctx.player_record.return_value = {"name": "Ria"}
        ctx.wait_for.side_effect = lambda label, check, timeout: self.assertTrue(check(), label)
        line = "Ria used /weather rain."
        ctx.system_chat.return_value = [line]
        native_tools.command(ctx, "guest", "/weather rain")
        ctx.say.assert_called_once_with("guest", "/weather rain")
        for wrong in ([], [line, line], ["Ana used /weather rain."]):
            ctx.system_chat.side_effect = [[line], wrong]
            with self.subTest(lines=wrong), self.assertRaisesRegex(AssertionError, "guest"):
                native_tools.command(ctx, "guest", "/weather rain")

    def test_new_actors_need_distinct_owners_and_matching_rendered_copies(self):
        before = {"host": {0xff000001}, "guest": {0xff000002}}
        first = dict(form=0xff000003, base=0x23abe, subject=31, model=True, root=[1, 2, 3], dead=False, mode="local")
        second = dict(first, form=0xff000004, subject=32)
        host = [dict(first, form=0xff000001, subject=1), first, second]
        one = dict(first, form=0xff000005, mode="copy", ready=True, registration=1)
        two = dict(one, form=0xff000006, subject=32, registration=2)
        self.assertTrue(native_tools.spawns(host, [two, one], before, 2))
        for guest in ([one], [one, one], [one, two, two], [one, dict(two, model=False)],
                      [one, dict(two, form=0xff000002)], [one, dict(two, base=0x23aba)]):
            with self.subTest(guest=guest):
                self.assertFalse(native_tools.spawns(host, guest, before, 2))
