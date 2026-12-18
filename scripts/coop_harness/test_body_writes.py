import unittest

from coop_harness.checks.body_writes import summarize


def row(ref, action, awake, **writes):
    return {"id": ref, "physics": {"action": action}, "bodies": [{"awake": awake}], "writes": writes}


class BodyWrites(unittest.TestCase):
    def test_counts_each_kind(self):
        got = summarize([row(1, 5, True, steer=3), row(1, 5, True, steer=2, sleep=1)])
        self.assertEqual(got[1]["writes"], {"steer": 5, "sleep": 1})

    def test_a_new_rest_placed_is_a_rest_not_a_repair(self):
        got = summarize([row(1, 5, True, place=1), row(1, 5, False), row(1, 6, True, place_asleep=1)])
        self.assertEqual((got[1]["rests"], got[1]["repairs"]), (2, 0))

    def test_a_place_at_the_same_rest_after_sleep_is_a_repair(self):
        got = summarize([row(1, 5, True, place=1), row(1, 5, False), row(1, 5, False, place_asleep=1)])
        self.assertEqual((got[1]["rests"], got[1]["repairs"]), (1, 1))

    def test_a_second_place_while_still_awake_is_neither(self):
        got = summarize([row(1, 5, True, place=1), row(1, 5, True, place=1)])
        self.assertEqual((got[1]["rests"], got[1]["repairs"]), (1, 0))

    def test_bodies_are_counted_apart(self):
        got = summarize([row(1, 5, True, place=1), row(2, 5, False), row(2, 5, False, place=1)])
        self.assertEqual((got[2]["rests"], got[2]["repairs"]), (1, 0))


if __name__ == "__main__":
    unittest.main()
