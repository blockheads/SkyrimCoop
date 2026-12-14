"""Game lock diagnostics shared by the current native build and scenarios."""
import io
import json
import unittest
from contextlib import redirect_stdout
from unittest.mock import MagicMock, Mock, patch

from .commands import Commands
from .errors import Inconclusive
from .game import Game
from .observations import Observations
from .runner import Runner

SITES = "SkyrimSE.exe+0x1 > SkyrimSE.exe+0x2 vs SkyrimSE.exe+0x3 > SkyrimSE.exe+0x4"
ORDER = f"lock order inversion [{SITES}]: thread 1 holds"
OURS = f"[ours] {ORDER}"
LIVE = f"live {ORDER}"
APART = f"[ours] kept apart by the frame: {ORDER}"


def status(*reports, **changes):
    sample = dict(enabled=True, disabled_by_request=False, edges=27, report_count=len(reports), reports=list(reports),
                  overlaps=[], too_deep=0, table_full=0, table_resets=0, stretches_overlapped=False, unmeasured_hooks=0)
    return {"lock_order": {**sample, **changes}}


class LockOrderTests(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = Mock(), Mock()
        self.host.read_status.return_value = self.guest.read_status.return_value = status()
        self.ctx = Mock(failure=AssertionError)
        self.ctx.game.side_effect = lambda name="": self.guest if name == "client" else self.host
        self.ctx.known_lock_patterns.return_value = set()
        self.ctx.lock_order_reports.side_effect = lambda: Observations.lock_order_reports(self.ctx)

    def test_lock_orders_the_frame_keeps_apart_never_fail_and_never_hide_a_risk(self):
        self.host.read_status.return_value = status(APART, OURS, "[ours] " + LIVE)
        found = self.ctx.lock_order_reports()
        self.assertFalse(found["kept apart: " + SITES][2])
        self.assertTrue(found[SITES][2])
        self.assertIn("live: " + SITES, found)
        # Once the two stretches ran at once in that game, a kept-apart report fails like any of ours.
        self.host.read_status.return_value = status(APART, stretches_overlapped=True)
        self.assertTrue(self.ctx.lock_order_reports()[SITES][2])

    def test_an_unmeasured_pass_through_hook_fails_the_lock_audit(self):
        self.assertEqual(self.ctx.lock_order_reports(), {})
        self.guest.read_status.return_value = status(unmeasured_hooks=1)
        baseline = self.ctx.lock_order_reports()
        self.assertTrue(baseline["unmeasured hooks"][2])
        # Unmeasured from boot, so already in every flow's baseline, it still fails every audit.
        self.assertEqual([ours for _, _, ours in Observations.new_lock_orders(self.ctx, baseline)], [True])
        self.guest.read_status.return_value = status(OURS)
        self.assertEqual(Observations.new_lock_orders(self.ctx, self.ctx.lock_order_reports()), [])

    def test_either_game_can_introduce_our_frame_at_an_engine_only_site(self):
        for first, second in [(self.host, self.guest), (self.guest, self.host)]:
            first.read_status.return_value = status(ORDER)
            second.read_status.return_value = status()
            baseline = self.ctx.lock_order_reports()
            second.read_status.return_value = status(OURS)
            self.assertEqual(Observations.new_lock_orders(self.ctx, baseline),
                             [("host" if second is self.host else "client", OURS, True)])

    def test_status_socket_and_fresh_heartbeat_both_carry_the_audit(self):
        sites = "SkyrimSE.exe+0x5 > SkyrimSE.exe+0x6"
        deadlock = f"[ours] self-deadlock [{sites}]: thread 2 asks for the write lock"
        self.host.rpc.return_value = dict(status(ORDER), ok=True)
        self.guest.rpc.return_value = None
        self.guest.control = MagicMock()
        heartbeat = self.guest.control / "status.json"
        heartbeat.read_text.return_value = json.dumps(dict(status(deadlock), ok=True, heartbeat_ms=10000))
        self.host.read_status.side_effect = lambda: Game.read_status(self.host)
        self.guest.read_status.side_effect = lambda: Game.read_status(self.guest)
        with patch("coop_harness.game.time.time", return_value=10):
            self.assertEqual(self.ctx.lock_order_reports(), {SITES: ("host", ORDER, False),
                                                            sites: ("client", deadlock, True)})
        with patch("coop_harness.game.time.time", return_value=14), self.assertRaisesRegex(Inconclusive, "client"):
            self.ctx.lock_order_reports()

    def test_a_reviewed_order_never_suppresses_a_live_overlap(self):
        self.ctx.known_lock_patterns.return_value = {SITES}
        self.guest.read_status.return_value = status(OURS, LIVE)
        self.assertEqual(self.ctx.lock_order_reports(), {"live: " + SITES: ("client", LIVE, False)})

    def test_end_comparison_fails_even_an_engine_only_live_overlap_at_a_reviewed_site(self):
        self.ctx.known_lock_patterns.return_value = {SITES}
        self.ctx.SCENE_KNOWN_WORLD = set()
        self.ctx.check_desync.return_value = self.ctx.check_dialogue_trace.return_value = []
        self.ctx.check_world.return_value = {}
        self.ctx.new_lock_orders.side_effect = lambda baseline: Observations.new_lock_orders(self.ctx, baseline)
        self.host.read_status.return_value = status(ORDER)
        baseline = self.ctx.lock_order_reports()
        self.host.read_status.return_value = status(ORDER, LIVE)
        with redirect_stdout(io.StringIO()), self.assertRaisesRegex(AssertionError, "overlapped live: host"):
            Runner.comparison_checks(self.ctx, set(), baseline, own_checks=True)

    def test_an_absent_or_partial_tracker_is_not_a_clean_sample(self):
        for broken in (None, {}, status(enabled=1), status(reports=None),
                       status(reports=["[ours] unreadable"]), status(report_count=False),
                       status(stretches_overlapped=None), status(unmeasured_hooks=-1)):
            with self.subTest(broken=broken), self.assertRaisesRegex(Inconclusive, "client"):
                self.guest.read_status.return_value = broken
                self.ctx.lock_order_reports()

    def test_a_tracker_that_failed_to_start_is_a_measured_failure(self):
        self.guest.read_status.return_value = status(enabled=False)
        with self.assertRaisesRegex(AssertionError, "client.*lock tracker unavailable"):
            self.ctx.lock_order_reports()

    def test_deliberately_disabled_tracking_is_visible_and_does_not_skip_the_other_game(self):
        self.host.read_status.return_value = status(enabled=False, disabled_by_request=True)
        self.guest.read_status.return_value = status(OURS)
        with redirect_stdout(io.StringIO()) as output:
            self.assertEqual(self.ctx.lock_order_reports()[SITES], ("client", OURS, True))
        self.assertIn("SKYRIMCOOP_LOCKORDER=0", output.getvalue())

    def test_delayed_publication_is_read_again_but_truncated_evidence_fails(self):
        self.host.read_status.side_effect = [status(report_count=1), status(OURS)]
        self.assertEqual(self.ctx.lock_order_reports()[SITES], ("host", OURS, True))
        self.assertEqual(self.host.read_status.call_count, 2)
        self.assertEqual(self.guest.read_status.call_count, 1)
        truncated = status(*([ORDER] * 64), report_count=65)
        self.host.read_status.side_effect = [truncated, truncated]
        with self.assertRaisesRegex(Inconclusive, "64 of 65 reports"):
            self.ctx.lock_order_reports()

    def test_locks_command_prints_real_counters_reports_and_overlap_text(self):
        overlap = f"{SITES}: 7 asks, 3 contended, 1 live"
        self.host.read_status.return_value = status(OURS, overlaps=[overlap])
        self.guest.read_status.return_value = {"frames": {"frames": 78}}
        with redirect_stdout(io.StringIO()) as output:
            Commands.command_locks(self.ctx, None)
        text = output.getvalue()
        self.assertIn("edges 27", text)
        self.assertIn(OURS, text)
        self.assertIn("overlap: " + overlap, text)
        self.assertIn("missing lock_order status", text)

    def test_soak_keeps_reports_and_distinguishes_missing_evidence_without_the_reload_loader(self):
        self.host.read_status.return_value = dict(status(OURS), reload=None)
        self.guest.read_status.return_value = {"heartbeat_ms": 1234}
        self.ctx.game_process.return_value = 42
        self.ctx.process_memory.return_value = {}
        snapshot = Commands.soak_snapshot(self.ctx)
        self.assertEqual(snapshot["host"]["locks"], [OURS])
        self.assertNotIn("lock_audit_problem", snapshot["host"])
        self.assertEqual(snapshot["guest"]["lock_audit_problem"], "missing lock_order status")
