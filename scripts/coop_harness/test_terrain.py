"""Replay both horse tracks without needing either game."""
import unittest

from .checks.terrain import bank_motion


LATE = 180_000  # microseconds a copy shows its driver late: 160 to 220 ms in sixteen recorded rides


def track(form, heights, late=0):
    return [dict(t=20_000 * i + late, position=[0, 0, z], position_3d=[0, 0, z], flags_3d=0, id=form,
                 world=1, actor_life=7, subject=42, registration=18 if form == 202 else None)
            for i, z in enumerate(heights)]


def bank(host, guest, driver="host"):
    before = {who: dict(world=1, horse=dict(form=form, life=7)) for who, form in (("host", 101), ("guest", 202))}
    return bank_motion(driver, 42, before, {"host": host, "guest": guest})


class BankMotion(unittest.TestCase):
    def test_only_the_extra_climbs_fail_even_when_the_horse_finishes_in_place(self):
        # W1 in 20261214-015843. The owner climbs once. The copy jumps, drops, then climbs again.
        host = track(101, [0, 0, 0, 134.5] + [134.5] * 25)
        guest = track(202, [0, 106.7, 0.7, 0.7, 112.2, 134.5] + [134.5] * 23, LATE)
        report = bank(host, guest)
        self.assertFalse(report.missing)
        self.assertEqual(len(report.failures), 2)
        self.assertIn("-106.0", report.failures[0])
        self.assertIn("+111.5", report.failures[1])
        for row in guest[1:4]:
            row["position_3d"][2] = 0
        self.assertFalse(bank(host, guest).failures)

    def test_a_single_climb_can_span_two_frames_without_a_reversal(self):
        host = track(101, [0, 0, 135] + [135] * 20)
        self.assertFalse(bank(host, track(202, [0, 70, 135] + [135] * 20, LATE)).failures)

    def test_a_second_climb_can_begin_before_the_copy_is_all_the_way_down(self):
        # W1 in native-mounts-bank 20261222-120106: the driver climbed twice. Its second climb cut the copy's descent.
        host = track(101, [0, 123.2, 85, 45, 5, 0, 131.4] + [131.4] * 20)
        self.assertFalse(bank(host, track(202, [0, 123.2, 85, 45, 131.4] + [131.4] * 22, LATE)).failures)
        # A climb the driver never made still fails, and so does one that ends elsewhere.
        extra = bank(host, track(202, [0, 123.2, 85, 45, 131.4, 45, 131.4] + [131.4] * 20, LATE)).failures
        self.assertEqual([line for line in extra if "extra" in line],
                         ["[guest] extra horse height step -86.4 at +0.100s", "[guest] extra horse height step +86.4 at +0.120s"])
        self.assertIn("extra", " ".join(bank(host, track(202, [0, 123.2, 85, 45, 88] + [88] * 22, LATE)).failures))

    def test_a_copy_cannot_climb_before_its_driver(self):
        host = track(101, [0] * 15 + [135] * 20)
        self.assertFalse(bank(host, track(202, [0] * 15 + [135] * 20, LATE)).failures)
        self.assertIn("extra horse height step +135.0", " ".join(bank(host, track(202, [0] * 12 + [135] * 23)).failures))

    def test_the_window_begins_between_two_driver_frames_on_a_slope(self):
        # At 310 ms the window starts at 10 ms, halfway down the first 20-unit step.
        host = track(101, [0] + [-20] * 24)
        guest = track(202, [0, -2] + [-20] * 23, 290_000)
        report = bank(host, guest)
        self.assertFalse(report.missing)
        self.assertFalse(report.failures)
        self.assertIn("8.0 outside", " ".join(report.notes))
        # The sample just before the boundary cannot excuse the full 20-unit difference.
        guest[1]["position"][2] = 0
        self.assertIn("10.0 outside", " ".join(bank(host, guest).failures))

    def test_a_jump_has_no_intermediate_height_at_the_window_boundary(self):
        host = track(101, [0] + [-70] * 24)
        guest = track(202, [0, -35] + [-70] * 23, 290_000)
        self.assertIn("35.0 outside", " ".join(bank(host, guest).failures))

    def test_a_slow_float_after_the_rock_cannot_hide_behind_a_perfect_stop(self):
        host = track(101, [0] * 70)
        guest = track(202, list(range(0, 57, 3)) + list(range(57, 0, -3)) + [0] * 32)
        self.assertIn("57.0 outside", " ".join(bank(host, guest).failures))

    def test_a_bobbing_driver_can_match_the_copy_but_cannot_excuse_drift(self):
        guest = track(202, [-256, -235] * 14)
        host = track(101, [-236, -255] * 14, LATE)
        report = bank(host, guest, "guest")
        self.assertFalse(report.failures)
        self.assertFalse(report.missing)
        host[-1]["position_3d"][2] = -220
        report = bank(host, guest, "guest")
        self.assertIn("15.0 outside", " ".join(report.failures))
        self.assertFalse(report.missing)

    def test_unseen_or_replaced_horse_cannot_pass(self):
        for field, value in (("registration", 19), ("id", 101), ("subject", 1), ("world", 2),
                             ("flags_3d", 1 << 20), ("t", 500_000), ("position_3d", None)):
            with self.subTest(field=field):
                guest = track(202, [0] * 24)
                guest[2][field] = value
                self.assertTrue(bank(track(101, [0] * 24), guest).missing)

    def test_the_copy_track_may_start_one_frame_before_its_driver(self):
        # W2 in native-mounts-bank 20261220-155453: the host's copy began 33 ms before the guest's own track.
        guest = track(202, [0] * 25)
        host = track(101, [0] * 25, -33_000)
        self.assertFalse(bank(host, guest, "guest").missing)
        host[0]["position_3d"][2] = 13
        self.assertIn("13.0 outside", " ".join(bank(host, guest, "guest").failures))
        self.assertTrue(bank(track(101, [0] * 25, -140_000), guest, "guest").missing)
        self.assertTrue(bank(track(101, [0] * 45), guest, "guest").missing)
        self.assertTrue(bank(track(101, [0] * 25), guest[:6] + guest[12:], "guest").missing)

    def test_tracks_must_share_the_stop_window(self):
        guest = track(202, [0] * 25)
        host = track(101, [0] * 25)
        self.assertFalse(bank(host, guest).missing)
        self.assertTrue(bank(host, guest[-10:]).missing)
        for row in guest:
            row["t"] += 320_000
        self.assertTrue(bank(host, guest).missing)
