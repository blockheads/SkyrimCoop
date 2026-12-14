"""A verdict and its saved measurements come from the same reads."""
import unittest
from unittest.mock import Mock, patch

from .checks import Missing
from .errors import Inconclusive, TestFailure
from .evidence import check, until
from .session import Session


def together(row):
    if any(who not in row for who in ("host", "guest")):
        raise Missing("missing player")
    return [f"{who} has {count}" for who, count in row.items() if count != 1]


class Evidence(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        self.ctx.observe = Mock()
        self.ctx.check_for_crash = Mock()
        self.wrong = dict(host=2, guest=0)
        self.right = dict(host=1, guest=1)

    def poll(self, *rows):
        self.read = Mock(side_effect=rows)

        def wait(label, predicate, seconds, *, explain):
            for _ in rows:
                if predicate():
                    return True
            raise self.ctx.failure(f"{label} after {seconds}s: {explain()}")

        self.ctx.wait_for = wait
        return until(self.ctx, "one each", self.read, together, 3)

    def evidence(self):
        self.assertEqual(self.ctx.observe.call_args.args, ("sample",))
        return self.ctx.observe.call_args.kwargs

    def test_settles_and_stops_at_the_first_agreement(self):
        self.assertIs(self.poll(None, self.wrong, self.right, self.wrong), self.right)
        self.assertEqual(self.read.call_count, 3)
        self.assertEqual(self.evidence()["row"], self.right)
        self.assertEqual(self.evidence()["differences"], [])

    def test_explanation_retains_both_differences_and_does_not_read_again(self):
        with self.assertRaisesRegex(TestFailure, "host has 2 .* guest has 0") as raised:
            self.poll(self.wrong)
        self.assertEqual(raised.exception.verdict, "FAIL")
        self.read.assert_called_once_with()
        self.assertEqual(self.evidence()["row"], self.wrong)
        self.assertEqual(self.evidence()["differences"], ["host has 2", "guest has 0"])

    def test_incomplete_round_keeps_last_complete_round(self):
        for missing in (None, {"guest": 1}, Inconclusive("busy")):
            with self.subTest(missing=missing), self.assertRaises(Inconclusive):
                self.poll(self.wrong, missing)
            self.assertEqual(self.evidence()["row"], self.wrong)
            self.assertTrue(self.evidence()["gap"]["reason"])
            self.assertEqual(self.read.call_count, 2)

    def test_late_match_cannot_replace_in_time_measurement(self):
        with patch("coop_harness.evidence.monotonic", side_effect=[1, 2, 4.01]), self.assertRaisesRegex(Inconclusive, "deadline"):
            self.poll(self.wrong, self.right)
        self.assertEqual(self.evidence()["row"], self.wrong)
        self.assertEqual(self.evidence()["gap"]["row"], self.right)

    def test_complete_mismatches_on_both_sides_of_the_deadline_still_fail(self):
        with patch("coop_harness.evidence.monotonic", side_effect=[1, 2, 4.01]), self.assertRaisesRegex(TestFailure, "host has 2") as raised:
            self.poll(self.wrong, self.wrong)
        self.assertEqual(raised.exception.verdict, "FAIL")
        self.assertEqual(self.evidence()["gap"]["differences"], self.evidence()["differences"])
        with patch("coop_harness.evidence.monotonic", side_effect=[1, 4.01]), self.assertRaises(Inconclusive):
            self.poll(self.wrong)

    def test_failure_to_record_does_not_replace_the_failed_check(self):
        self.ctx.observe.side_effect = ValueError("unsupported reading")
        with self.assertRaisesRegex(TestFailure, "guest has 0"):
            self.poll(self.wrong)
        self.assertIn("unsupported reading", str(self.ctx.cleanup_errors[0]))

    def test_false_and_empty_are_readings(self):
        for row in (False, 0, "", [], {}):
            with self.subTest(row=row):
                result = until(self.ctx, "cleared", lambda: row, lambda actual: ["still there"] if actual else [], 5)
                self.assertIs(result, row)
                self.assertIs(self.evidence()["row"], row)

    def test_setup_failure_and_missing_reading_are_inconclusive(self):
        with self.assertRaises(Inconclusive):
            check(self.ctx, "initial", self.wrong, together, setup=True)
        with self.assertRaises(Inconclusive):
            check(self.ctx, "under way", None, together)
        with self.assertRaisesRegex(TestFailure, "guest has 0") as raised:
            check(self.ctx, "under way", self.wrong, together)
        self.assertEqual(raised.exception.verdict, "FAIL")

    def test_crash_or_impossible_transition_takes_priority_over_a_gap(self):
        self.ctx.check_for_crash.side_effect = TestFailure("host crashed")
        with self.assertRaisesRegex(TestFailure, "host crashed"):
            until(self.ctx, "in party", lambda: None, together, 2, setup=True)
        with self.assertRaisesRegex(TestFailure, "replaced"):
            self.poll(self.wrong, TestFailure("actor replaced"), self.right)
        self.assertEqual(self.read.call_count, 2)
