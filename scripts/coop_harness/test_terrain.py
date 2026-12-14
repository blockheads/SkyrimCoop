"""Replay both horse tracks without needing either game."""
import unittest

from .checks.terrain import bank_motion


def track(form, heights):
    return [dict(t=20_000 * i, position=[0, 0, z], position_3d=[0, 0, z], flags_3d=0, id=form,
                 world=1, actor_life=7, subject=42, registration=18 if form == 202 else None)
            for i, z in enumerate(heights)]


def bank(host, guest, driver="host"):
    before = {who: dict(world=1, horse=dict(form=form, life=7)) for who, form in (("host", 101), ("guest", 202))}
    return bank_motion(driver, 42, before, {"host": host, "guest": guest})


class BankMotion(unittest.TestCase):
    def test_only_the_extra_climbs_fail_even_when_the_horse_finishes_in_place(self):
        # W1 in 20261214-015843. The owner climbs once. The copy jumps, drops, then climbs again.
        host = track(101, [0, 0, 0, 134.5] + [134.5] * 25)
        guest = track(202, [0, 106.7, 0.7, 0.7, 112.2, 134.5] + [134.5] * 23)
        report = bank(host, guest)
        self.assertFalse(report.missing)
        self.assertEqual(len(report.failures), 2)
        self.assertIn("-106.0", report.failures[0])
        self.assertIn("+111.5", report.failures[1])
        for row in guest[1:4]:
            row["position_3d"][2] = 0
        self.assertFalse(bank(host, guest).failures)

    def test_an_unsteady_driver_leaves_the_stop_open_but_cannot_excuse_drift(self):
        guest = track(202, [-256, -235] * 14)
        host = track(101, [-236, -255] * 14)
        report = bank(host, guest, "guest")
        self.assertFalse(report.failures)
        self.assertIn("did not come to rest", " ".join(report.missing))
        host[-1]["position_3d"][2] = -220
        report = bank(host, guest, "guest")
        self.assertIn("15.0 outside", " ".join(report.failures))
        self.assertTrue(report.missing)

    def test_unseen_or_replaced_horse_cannot_pass(self):
        for field, value in (("registration", 19), ("id", 101), ("subject", 1), ("world", 2),
                             ("flags_3d", 1 << 20), ("t", 500_000), ("position_3d", None)):
            with self.subTest(field=field):
                guest = track(202, [0] * 24)
                guest[2][field] = value
                self.assertTrue(bank(track(101, [0] * 24), guest).missing)

    def test_tracks_must_share_the_stop_window(self):
        guest = track(202, [0] * 25)
        host = track(101, [0] * 25)
        self.assertFalse(bank(host, guest).missing)
        self.assertTrue(bank(host, guest[-10:]).missing)
        guest[-1]["position"][0] = 3
        self.assertIn("moving horizontally", " ".join(bank(host, guest).missing))
