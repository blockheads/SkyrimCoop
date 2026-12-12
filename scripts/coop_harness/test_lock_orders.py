"""Game lock diagnostics shared by the current native build and scenarios."""
import unittest
from unittest.mock import Mock


class LockOrderTests(unittest.TestCase):
    def test_lock_orders_the_frame_keeps_apart_never_fail_and_never_hide_a_risk(self):
        from coop_harness.observations import Observations
        sites = "SkyrimSE.exe+0x1 > SkyrimSE.exe+0x2 vs SkyrimSE.exe+0x3 > SkyrimSE.exe+0x4"
        ctx = Mock()
        ctx.known_lock_patterns.return_value = set()
        reports = [f"[ours] kept apart by the frame: lock order inversion [{sites}]: thread 1 holds",
                   f"[ours] lock order inversion [{sites}]: thread 2 holds",
                   f"[ours] live lock order inversion [{sites}]: thread 1 holds"]
        ctx.game.return_value.read_status.return_value = {"lock_order": {"reports": reports}}
        found = Observations.lock_order_reports(ctx)
        self.assertFalse(found["kept apart: " + sites][2])
        self.assertTrue(found[sites][2])
        self.assertIn("live: " + sites, found)
        # Once the two stretches ran at once in that game, a kept-apart report fails like any of ours.
        ctx.game.return_value.read_status.return_value = {"lock_order": {"reports": reports[:1], "stretches_overlapped": True}}
        self.assertTrue(Observations.lock_order_reports(ctx)[sites][2])

    def test_an_unmeasured_pass_through_hook_fails_the_lock_audit(self):
        from coop_harness.observations import Observations
        ctx = Mock()
        ctx.known_lock_patterns.return_value = set()
        ctx.game.return_value.read_status.return_value = {"lock_order": {"reports": [], "unmeasured_hooks": 1}}
        self.assertTrue(Observations.lock_order_reports(ctx)["unmeasured hooks"][2])
        ctx.game.return_value.read_status.return_value = {"lock_order": {"reports": [], "unmeasured_hooks": 0}}
        self.assertEqual(Observations.lock_order_reports(ctx), {})
        # Unmeasured from boot, so already in every flow's baseline: it still fails the flow's audit.
        ctx.game.return_value.read_status.return_value = {"lock_order": {"reports": [], "unmeasured_hooks": 1}}
        ctx.lock_order_reports.side_effect = lambda: Observations.lock_order_reports(ctx)
        baseline = ctx.lock_order_reports()
        self.assertEqual([ours for _, _, ours in Observations.new_lock_orders(ctx, baseline)], [True])
        # Any other report in the baseline is still left out.
        sites = "SkyrimSE.exe+0x1 > SkyrimSE.exe+0x2 vs SkyrimSE.exe+0x3 > SkyrimSE.exe+0x4"
        ctx.game.return_value.read_status.return_value = {"lock_order": {"reports": [f"[ours] lock order inversion [{sites}]"]}}
        self.assertEqual(Observations.new_lock_orders(ctx, ctx.lock_order_reports()), [])
