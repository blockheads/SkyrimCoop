"""A wait's time runs with the slower game."""
import unittest
from unittest.mock import Mock, patch

from . import pace


class PlayedTime(unittest.TestCase):
    def setUp(self):
        self.now = 100.0
        clock = patch.object(pace, "monotonic", lambda: self.now)
        clock.start()
        self.addCleanup(clock.stop)
        self.pace = pace.Pace()

    def run_for(self, seconds, **speeds):
        """Seconds of play that pass while each game runs at its frames a second, read every half second."""
        start, frames = self.pace.played(), dict.fromkeys(speeds, 0.0)
        for game in speeds:
            self.pace.saw(game, 0)
        for _ in range(int(seconds / pace.EVERY)):
            self.now += pace.EVERY
            for game, speed in speeds.items():
                frames[game] += speed * pace.EVERY
                self.pace.saw(game, frames[game])
        return self.pace.played() - start

    def test_full_speed_is_real_time(self):
        self.assertAlmostEqual(self.run_for(10, host=60, guest=60), 10)
        self.assertAlmostEqual(self.run_for(10, host=144, guest=60), 10)

    def test_the_slower_game_sets_the_pace(self):
        self.assertAlmostEqual(self.run_for(10, host=60, guest=24), 4, delta=0.5)

    def test_a_frozen_game_still_runs_out_of_time(self):
        self.assertAlmostEqual(self.run_for(30, host=60, guest=0), 10, delta=0.5)

    def test_a_game_no_longer_read_slows_nothing(self):
        self.run_for(5, guest=24)
        self.now += pace.STALE
        start = self.pace.played()
        self.now += 10
        self.assertAlmostEqual(self.pace.played() - start, 10)

    def test_a_new_game_counts_its_frames_anew(self):
        self.pace.saw("guest", 9000)
        self.now += 1
        self.pace.saw("guest", 5)
        start = self.pace.played()
        self.now += 1
        self.assertAlmostEqual(self.pace.played() - start, 1)

    def test_a_game_is_read_twice_a_second_at_most(self):
        guest = Mock(**{"rpc.return_value": dict(ok=True, frame=7)})
        for step in (0, 0.2, 0.2, 0.2):
            self.now += step
            self.pace.watch([guest])
        self.assertEqual(guest.rpc.call_count, 2)
        guest.rpc.return_value = None  # it loads
        self.now += 1
        self.pace.watch([guest])
