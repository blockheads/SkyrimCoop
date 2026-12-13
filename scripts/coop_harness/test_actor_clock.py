"""Synthetic status intervals for the native actor timer check."""
import unittest
from unittest.mock import Mock, patch

from .scenarios import travel


def sample(hour, host_clock, host_elapsed, guest_clock, guest_elapsed):
    def timer(clock, elapsed):
        return dict(hour=hour, scale=20, process=clock, elapsed=elapsed, effect=7, duration=1440,
                    paused=1, remaining=7200)
    return {"host": timer(host_clock, host_elapsed), "guest": timer(guest_clock, guest_elapsed)}


class ActorClock(unittest.TestCase):
    def test_reads_the_player_from_the_same_status_as_the_clock(self):
        ctx = Mock(failure=AssertionError)
        effect = dict(spell=0xFB99A, effect=7, flags=0, elapsed=3, duration=1440)
        game = dict(time=dict(raw_days=1, hour=2, scale=20), process_seconds=19)
        ctx.player_command.return_value = dict(game=game, world={"20": dict(effects=[effect])})
        timer = travel._timer(ctx, "guest")
        ctx.player_command.assert_called_once_with("guest", {"cmd": "status"})
        self.assertEqual((timer["process"], timer["elapsed"], timer["hour"]), (19, 3, 26))
        del game["process_seconds"]
        with self.assertRaisesRegex(AssertionError, "process_seconds"):
            travel._timer(ctx, "guest")

    def test_walk_requires_live_progress_on_both_games(self):
        before = sample(12, 200, 5, 100, 8)
        travel._timer_deltas(before, sample(12.01, 202, 7, 102, 10), 2)
        for clock, elapsed in ((100, 8), (102, 8), (0, 10)):
            with self.subTest(clock=clock, elapsed=elapsed), self.assertRaises(ValueError):
                travel._timer_deltas(before, sample(12.01, 202, 7, clock, elapsed), 2)

    def test_two_hours_across_midnight_age_both_once(self):
        before = sample(travel._hours(dict(raw_days=3, hour=23)), 200, 5, 100, 8)
        hour = travel._hours(dict(raw_days=4, hour=1))
        travel._timer_deltas(before, sample(hour, 560, 365, 460, 368), 4, wait_hours=2)
        for clock, elapsed in ((100, 8), (460, 8), (460, 728), (820, 728)):
            with self.subTest(clock=clock, elapsed=elapsed), self.assertRaises(ValueError):
                travel._timer_deltas(before, sample(hour, 560, 365, clock, elapsed), 4, wait_hours=2)

    def test_loads_differ_and_only_the_leader_gets_the_extra_time(self):
        before = sample(12, 200, 5, 100, 8)
        # The host calendar advanced 180 actor seconds, including four of ordinary play.
        host_led = sample(13, 204, 185, 101, 9)
        guest_led = sample(13, 204, 9, 101, 185)
        travel._timer_deltas(before, host_led, 7, leader="host")
        travel._timer_deltas(before, guest_led, 7, leader="guest")
        for wrong in (host_led, sample(13, 204, 185, 101, 185), sample(13, 204, 9, 101, 9),
                      sample(13, 204, 9, 101, 189), sample(13, 204, 9, 277, 185)):
            with self.subTest(wrong=wrong), self.assertRaises(ValueError):
                travel._timer_deltas(before, wrong, 7, leader="guest")

    def test_expired_or_dispelled_rows_cannot_stand_in_for_the_fixture(self):
        live = dict(spell=0xFB99A, effect=7, flags=0, elapsed=60, duration=1440)
        invalid = [dict(live, spell=1), dict(live, flags=0x40000), dict(live, elapsed=1440)]
        self.assertIsNone(travel._blessing(invalid))
        self.assertEqual(travel._blessing(invalid + [live]), live)

    def test_pause_proof_excludes_the_step_itself(self):
        before = sample(12, 200, 5, 100, 8)
        step = sample(13, 380, 185, 280, 188)
        for timer in step.values():
            timer["remaining"] = 3600
        drift = dict(step, guest=dict(step["guest"], elapsed=188.25))
        ctx = Mock(failure=AssertionError)

        def observe(label, still, timeout, **kwargs):
            self.assertFalse(still())
            self.assertFalse(still())
            with self.assertRaisesRegex(AssertionError, "changed while paused"):
                still()

        ctx.wait_for.side_effect = observe
        with patch.object(travel, "_timers", side_effect=[before, step, drift]), patch.object(travel, "time") as clock:
            clock.monotonic.side_effect = [0, 1, 1.25]
            travel._check_pause(ctx)
