"""Game lock diagnostics shared by the current native build and scenarios."""
import io
import json
import unittest
from contextlib import redirect_stdout
from unittest.mock import MagicMock, Mock, patch

from .offline import Failed
from .commands import Commands
from .registry import Registry
from .errors import Inconclusive
from .game import Game
from .observations import Observations
from .attempt import Attempt
import re
from coop_harness.common import ROOT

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
        self.ctx = Mock(failure=Failed)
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
        self.ctx.lock_order_reports.side_effect = lambda samples: Observations.lock_order_reports(self.ctx, samples)
        self.ctx.registry = Registry()
        self.ctx.registry.add("visit", [], Mock(), doc="visit")
        self.ctx.KNOWN_CRASHES = {}
        attempt = Attempt(self.ctx, "visit", False)
        with redirect_stdout(io.StringIO()), self.assertRaisesRegex(Failed, "overlapped live: host"):
            attempt.locks("", status(ORDER, LIVE))

    def test_an_absent_or_partial_tracker_is_not_a_clean_sample(self):
        for broken in (None, {}, status(enabled=1), status(reports=None),
                       status(reports=["[ours] unreadable"]), status(report_count=False),
                       status(stretches_overlapped=None), status(unmeasured_hooks=-1)):
            with self.subTest(broken=broken), self.assertRaisesRegex(Inconclusive, "client"):
                self.guest.read_status.return_value = broken
                self.ctx.lock_order_reports()

    def test_a_tracker_that_failed_to_start_is_a_measured_failure(self):
        self.guest.read_status.return_value = status(enabled=False)
        with self.assertRaisesRegex(Failed, "client.*lock tracker unavailable"):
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


class LockOrderPassThroughTests(unittest.TestCase):
    def test_every_pass_through_hook_fits_the_list(self):
        # A hook past the list reads as ours: the engine's own lock orders then fail flows.
        root = ROOT
        header = (root / "Code/hooks/BSCore/LockOrderAttribution.h").read_text()
        limit = int(re.search(r"kMaxPassThrough = (\d+)", header).group(1))
        calls = sum(path.read_text(errors="ignore").count("LockOrder::IgnoreFrames(") for layer in ("hooks", "engine", "plugin", "harness") for path in (root / "Code" / layer).rglob("*.cpp"))
        self.assertGreater(calls, 0)
        self.assertLessEqual(calls, limit)

    def test_ignored_hooks_never_pass_real_pointer(self):
        # Passing &Real/Real to a callback emits out-of-line Detour::Real and leaves both
        # Detour::Real and the callback frame above the ignored Hook, defeating IgnoreFrames.
        # Only CheckItem and MoveJob may pass &Real, and only because their std::optional
        # callbacks return std::nullopt on pass-through so Hook calls Real directly; &Real is
        # only invoked when our callback rewrites the condition or runs the player's own move
        # (where our callback frame intentionally marks the stack as [ours]). Dispatch (36991) may pass &Real only for
        # a kill, and must call Real(apTask) itself on every other task: in the c55864885 plugin that call is the
        # trampoline inlined into Hook (Pairs.cpp:209, no Detour::Real frame); &Real reaches our callback for kills only.
        allowed = {"Code/hooks/Intercepts/Scripts.cpp:CheckItem", "Code/hooks/Intercepts/Scripts.cpp:MoveJob",
                   "Code/hooks/Intercepts/Pairs.cpp:Dispatch"}
        shapes = {"Code/hooks/Intercepts/Pairs.cpp:Dispatch":
                  r"^\s*static constexpr bool kRecorded = false;\s*static void Hook\(const BSPackedTask\* apTask\)\s*\{\s*"
                  r"if \(s_callbacks\.dispatch && apTask->type == BSPackedTask::kKill\)\s*"
                  r"return s_callbacks\.dispatch\(apTask, &Real\);\s*Real\(apTask\);\s*\}\s*$"}
        root = ROOT
        broken = []
        checked_allowed = set()
        for path in sorted((root / "Code/hooks").rglob("*.cpp")):
            text = path.read_text(errors="ignore")
            ignored = {
                entry.split("<", 1)[0]
                for entry in re.findall(r"LockOrder::IgnoreFrames\((?:Hooks::)?EntryOf<([^>]+)>\(\)\)", text)
            }
            if not ignored:
                continue
            for match in re.finditer(r"struct\s+(\w+)\s*:\s*(?:Hooks::)?Detour<[^>]+>\s*\{(.*?)\n\};", text, re.S):
                name, body = match.group(1), match.group(2)
                if name not in ignored:
                    continue
                if re.search(r"[,(]\s*&?(?:Detour<[^>]+>::|Command::)?Real\b", body):
                    key = f"{path.relative_to(root)}:{name}"
                    if key in shapes:
                        self.assertRegex(body, shapes[key], f"{key} passes Real beyond the proven kill-only shape")
                        checked_allowed.add(key)
                    elif key in allowed:
                        self.assertRegex(body, r"if\s*\(\s*const\s+auto\s+\w+\s*=\s*calls->(?:condition|move)\([^)]*&Real\)\s*\)\s*return\s+\*\w+;\s*return\s+Real\(")
                        checked_allowed.add(key)
                    else:
                        broken.append(key)
        self.assertEqual(checked_allowed, allowed)
        self.assertEqual(broken, [], f"Ignored pass-through hooks pass Real to a callback: {broken}")
