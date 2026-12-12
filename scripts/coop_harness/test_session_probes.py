"""Admission and save observations without running Skyrim."""
import unittest
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.join import JoinActions
from .scenarios import join


class SaveProbes(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=AssertionError)
        self.identity = dict(character="0BADF00D", modded=True, game_modded=True)
        self.reuse = dict(outcome="joined", world=42, from_store=True, retried=False, payload_bytes=0)

    def test_catalogue_ids_and_flags_are_read_without_a_setter(self):
        ctx = self.ctx
        ctx.player_command.side_effect = [dict(characters=[0xBADF00D, 0, 0xBADF00D]),
                                          dict(character=0, modded=False, game_modded=True)]
        self.assertEqual(JoinActions.scan_saves(ctx, ""), dict(characters=["00000000", "0BADF00D"]))
        self.assertEqual(JoinActions.current_character(ctx, ""), dict(self.identity, character="00000000", modded=False))
        self.assertEqual(ctx.player_command.call_args_list, [
            call("", {"cmd": "scan_saves"}), call("", {"cmd": "current_character"})])

    def test_no_missing_ids_or_flags_are_interpreted_as_qasmoke(self):
        for reply in ({}, {"character": 0, "modded": True}, {"character": False, "modded": 0, "game_modded": False}):
            self.ctx.player_command.return_value = reply
            with self.assertRaises(AssertionError):
                JoinActions.current_character(self.ctx, "")
        for ids in (None, [False], [-1], [2**32]):
            self.ctx.player_command.return_value = dict(characters=ids)
            with self.assertRaises(AssertionError):
                JoinActions.scan_saves(self.ctx, "")

    def test_requires_new_world_and_verified_cache_hit_without_retry(self):
        for change in (dict(world=41), dict(outcome="loading"), dict(from_store=False), dict(retried=True),
                       dict(payload_bytes=False), dict(payload_bytes=10)):
            self.ctx.player_command.return_value = dict(game=dict(join=dict(timings=dict(self.reuse, **change))))
            with self.subTest(change=change), self.assertRaises(AssertionError):
                join._require_reused(self.ctx, 42)

    def test_unsafe_unflagged_load_restores_through_another_load_before_f5(self):
        ctx = self.ctx
        before = dict(self.identity, character="00000000", modded=False)
        ctx.current_character.side_effect = [before, dict(self.identity, modded=False), before]
        ctx.wait_for.side_effect = lambda label, predicate, timeout: self.assertTrue(predicate())
        ctx.player_command.side_effect = [dict(game=dict(join=dict(ahead=3))),
                                          dict(game=dict(join=dict(ahead=4))),
                                          dict(game=dict(join=dict(timings=self.reuse)))]
        with ExitStack() as stack:
            wait = stack.enter_context(patch.object(join.native_save, "wait_world", side_effect=[41, 42, 43]))
            stack.enter_context(patch.object(join.native_save, "save_path", side_effect=[Path("other.ess"), Path("own.ess")]))
            stack.enter_context(patch.object(join.native_save, "checkpoint"))
            with self.assertRaisesRegex(AssertionError, "Unsafe save character"):
                join.scenario_host_quicksaves_after_loading_unflagged_save(ctx)
        self.assertEqual(wait.call_args_list, [call(ctx), call(ctx, 41), call(ctx, 42)])
        self.assertEqual(ctx.console_on.call_args_list, [call("", "load other"), call("", "load own")])
        ctx.make_host_quicksave.assert_not_called()
