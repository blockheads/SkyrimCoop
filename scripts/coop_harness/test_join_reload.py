"""Observe real Journal transitions and party reloads without launching Skyrim."""
import unittest
from unittest.mock import Mock, call

from .actions.join import _close_journal
from .common import ESCAPE_KEY, JOURNAL_SYSTEM, TAB_KEY


def observe(label, predicate, timeout, **kwargs):
    for _ in range(8):
        if result := predicate():
            return result
    raise AssertionError(label)


class JournalExit(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=AssertionError)
        self.ctx.wait_for.side_effect = observe

    def test_each_key_waits_for_a_page_change_or_the_journal_to_close(self):
        ctx = self.ctx
        pages = iter([17, 17, None, 1, 1, 1, 0, 0])
        ctx.menu_var.side_effect = lambda *args: next(pages)
        ctx.menus.side_effect = lambda who: set() if ctx.tap_key.call_count == 3 else {"Journal Menu"}
        ctx.takes_input.side_effect = [False, True]

        _close_journal(ctx, "client")

        self.assertEqual(ctx.tap_key.call_args_list, [call("client", ESCAPE_KEY), call("client", ESCAPE_KEY),
                                                      call("client", TAB_KEY)])
        ctx.menu_var.assert_called_with("client", "Journal Menu", JOURNAL_SYSTEM + "iCurrentState")
        self.assertEqual(ctx.takes_input.call_count, 2)
        ctx.player_command.assert_not_called()

    def test_stuck_list_does_not_get_repeated_keys(self):
        ctx = self.ctx
        ctx.menus.return_value = {"Journal Menu"}
        ctx.menu_var.return_value = 1
        with self.assertRaisesRegex(AssertionError, "backs out"):
            _close_journal(ctx, "")
        ctx.tap_key.assert_called_once_with("", ESCAPE_KEY)

    def test_an_already_closed_journal_gets_no_key(self):
        self.ctx.menus.return_value = {"HUD Menu"}
        self.ctx.takes_input.return_value = True
        _close_journal(self.ctx, "client")
        self.ctx.tap_key.assert_not_called()
