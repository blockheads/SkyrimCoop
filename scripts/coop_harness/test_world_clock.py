"""The shared world's check: weather, calendar and how fast each game's clock runs."""
import unittest
from unittest.mock import Mock

from coop_harness.evidence import until
from coop_harness.fixtures import Fixtures


def party(host, guest):
    ctx = Mock()
    ctx.game_state.return_value = {"time": {"hour": 12.0}}
    ctx.same_calendar.return_value = True
    ctx.clock_speed.side_effect = {"": host, "client": guest}.get
    return ctx


class WorldClockTests(unittest.TestCase):
    def test_one_rate_for_every_game(self):
        for rate in (1.0, 0.8):
            self.assertEqual(Fixtures.world_sync_problems(party(rate, rate)), [])

    def test_a_game_running_at_its_own_rate(self):
        # Measured 2026-12-18: the host after a guest's death slow down ended.
        self.assertEqual(Fixtures.world_sync_problems(party(20.263519287109375, 1.0)),
                         ["clock rate differs: host 20.26, guest 1.00"])

    def test_a_slowdown_in_flight_is_waited_for(self):
        # A kill cam slows its own game first. The end checks read again until the other follows.
        ctx = party(1.0, 1.0)
        ctx.clock_speed.side_effect = [1.0, 0.25, 0.25, 0.25]
        ctx.wait_for = lambda label, read, timeout, **_: any(read() for _ in range(5))
        row = until(ctx, "the guest follows the host", lambda: Fixtures.world_sync_problems(ctx), list, 5)
        self.assertEqual((row, ctx.clock_speed.call_count), ([], 4))

    def test_an_unread_rate_is_no_agreement(self):
        for rates in ((None, None), (1.0, None)):
            self.assertEqual(len(Fixtures.world_sync_problems(party(*rates))), 1)


if __name__ == "__main__":
    unittest.main()
