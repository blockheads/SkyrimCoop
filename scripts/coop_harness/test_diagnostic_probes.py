"""Diagnostic requests and window arithmetic without a running plugin or a log directory."""
import unittest
from unittest.mock import Mock, call

from functools import partial
from .errors import TestFailure
from .offline import Failed as Failure
from . import probes, smoothness
from .actions.combat import CombatActions
from .actions.together import TogetherActions
from .profiling import Profiling
from .runner import report_text
from .checks import Missing, v1


def sample(count=1):
    return {"ok": True, "counters": {"session pump us": {"count": count, "sum": 8 * count, "max": 8 if count else 0}}}


class DiagnosticProbes(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=Failure)

    def test_failure_text_fits_one_command_even_when_the_limit_cuts_a_character(self):
        text = report_text("door", "bad\nline\t\u202e" + "猫" * 200)
        self.assertTrue(text.startswith("door: bad line"))
        self.assertTrue(text.isprintable())
        self.assertLessEqual(len(("/bug " + text).encode()), 200)
        self.assertNotIn("\ufffd", text)

    def test_profile_resets_at_start_and_reads_live_maxima_even_without_status_counters(self):
        game = Mock()
        game.name = "client"
        game.read_status.return_value = {"line": {"online": True}}
        game.rpc.return_value = {"ok": True, "frames": {"frames": 71, "stalls": 1}, "perf": {}}
        self.ctx.player_command.side_effect = [sample(300), sample(7)]
        Profiling.perf_sample(self.ctx, game, reset=True)
        end = Profiling.perf_sample(self.ctx, game)
        self.assertEqual(end["counters"]["session pump us"], {"count": 7, "sum": 56, "max": 8})
        self.assertEqual(self.ctx.player_command.call_args_list, [
            call("client", {"cmd": "counters", "reset": True}), call("client", {"cmd": "counters", "reset": False})])

    def test_zero_outcomes_are_observations_but_missing_ones_are_errors(self):
        reply = sample(0)
        reply["counters"]["copy combat refused"] = {"count": 0, "sum": 0, "max": 0}
        reply["counters"]["health asked"] = {"count": 2, "sum": 610, "max": 310}
        self.ctx.player_command.return_value = reply
        self.assertEqual(CombatActions.counter(self.ctx, "", "copy combat refused"), 0)
        self.assertEqual(probes.value(self.ctx, "", "health asked", "sum"), 610)
        with self.assertRaisesRegex(Failure, "projectile E4CB5"):
            CombatActions.counter(self.ctx, "", "projectile E4CB5")
        self.ctx.player_command.return_value = {"ok": True}
        with self.assertRaisesRegex(Failure, "pump"):
            probes.read(self.ctx, "")

    def test_wire_wrap_and_sent_graph_points_are_measured_in_the_same_window(self):
        start = sample()
        start["wire"] = {"sent": 2**32 - 20, "received": 7}
        end = sample(12)
        end["wire"] = {"sent": 10, "received": 107}
        end["counters"]["sent NotifyGraphPoint bytes"] = {"count": 2, "sum": 700, "max": 500}
        self.ctx.player_command.side_effect = [start, end, sample()]
        before = (10, *smoothness.wire_sample(self.ctx, "")[1:])
        after = (12, *smoothness.wire_sample(self.ctx, "")[1:])
        self.assertEqual(smoothness.wire_rate(before, after), {"sent_s": 15, "received_s": 50})
        self.assertEqual(smoothness.message_bytes(before, after),
                         {"NotifyGraphPoint": {"bytes_s": 350, "count_s": 1.0, "bytes_each": 350.0}})
        with self.assertRaisesRegex(TestFailure, "reset"):
            smoothness.message_bytes(after, before)
        with self.assertRaisesRegex(Failure, "wire totals"):
            smoothness.wire_sample(self.ctx, "")

    def test_each_speaker_uses_its_own_cursor_and_repeated_calls_are_counted(self):
        heard = {"actor": 13, "file": "lucan.fuz", "replay": True}
        self.ctx.player_command.side_effect = [
            {"next_voice": 70}, {"next_voice": 32},
            {"voices": [dict(heard, actor=7, replay=False), heard]},
            {"voices": [heard, heard, dict(heard, replay=False), dict(heard, actor=7)]}]
        self.ctx.voice_calls = partial(TogetherActions.voice_calls, self.ctx)
        TogetherActions.voice_log_mark(self.ctx)
        self.assertEqual(TogetherActions.voice_starts(self.ctx, "", 7), {"lucan.fuz": 1})
        self.assertEqual(TogetherActions.voice_starts(self.ctx, "guest", 13), {"lucan.fuz": 2})
        self.assertEqual(self.ctx.player_command.call_args_list[-2:], [
            call("", {"cmd": "flush_log", "voices_since": 70}),
            call("client", {"cmd": "flush_log", "voices_since": 32})])

    def test_save_check_needs_live_pump_observations_and_rejects_frozen_or_overlapping_updates(self):
        before = dict(total=7, frozen=1, vm_missing=0, update_overlaps=1)
        for change, why in [({}, "no between-frame"), (dict(total=9, frozen=2), "frozen"),
                            (dict(total=9, vm_missing=1), "unavailable"), (dict(total=9, update_overlaps=2), "overlapped")]:
            sample = dict(before=before, after=dict(before, **change))
            with self.subTest(change=change):
                if "frozen" in change or "update_overlaps" in change:
                    self.assertIn(why, " ".join(v1.updates(sample)))
                else:
                    with self.assertRaisesRegex(Missing, why):
                        v1.updates(sample)
        self.assertFalse(v1.updates(dict(before=before, after=dict(before, total=9))))
