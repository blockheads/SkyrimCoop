"""A copy shown late is noted when the wait was not ours, and named when it was."""
import unittest

from .checks import population

UNSEEN = "(1305 ms after its model, 420 ms when last checked, hidden NPC, outside 9712, the player inside 133C6)"
INSIDE = "(1010 ms after its model, 960 ms when last checked, hidden NPC, inside 133C6, the player inside 133C6)"


def reveal(when, reason="pose", told="", copy="FF000D00"):
    return when, copy, reason, told


class LateReveals(unittest.TestCase):
    def judge(self, *reveals, count=None, loads=(), **options):
        return population.late_reveals("guest", len(reveals) if count is None else count, list(reveals), loads, **options)

    def test_a_place_that_comes_after_a_load_is_the_loads(self):
        arriving = reveal(11_500, "position"), reveal(12_000, "position", copy="FF000D01")
        self.assertEqual(self.judge(*arriving, loads=[10_000]),
                         (["guest showed 2 copies after a load before their place came: FF000D00, FF000D01"], []))
        self.assertEqual(self.judge(reveal(11_000), loads=[10_000]), ([], ["FF000D00 after pose"]))
        self.assertEqual(self.judge(reveal(15_001, "position"), loads=[10_000]), ([], ["FF000D00 after position"]))

    def test_only_this_runs_reveals_count_and_a_lost_one_stays_late(self):
        old, new = reveal(1_000), reveal(11_000, "position", copy="FF000D01")
        self.assertEqual(self.judge(old, new, count=1, loads=[10_000])[1], [])
        self.assertEqual(self.judge(new, count=2, loads=[10_000])[1], ["one no longer in the log"])

    def test_only_the_stopped_hosts_copy_gets_a_half_second_for_its_pose_or_place(self):
        for when, copy, reason, excused in ((11_000, "FF000BAB", "pose", True), (12_400, "FF000BAB", "position", True),
                                            (12_600, "FF000BAB", "pose", False), (9_999, "FF000BAB", "pose", False),
                                            (11_000, "FF000D00", "pose", False), (11_000, "FF000BAB", "model", False)):
            with self.subTest(when=when, copy=copy, reason=reason):
                notes, late = self.judge(reveal(when, reason, copy=copy), host_stop=(10_000, 12_000, "FF000BAB"))
                self.assertEqual(late, [] if excused else [f"{copy} after {reason}"])
                self.assertEqual([f"{when - 12_000:+d} ms from resume" in note for note in notes], [True] * excused)

    def test_an_outdoor_npc_whose_second_ran_out_behind_an_interior_door_is_noted(self):
        self.assertEqual(self.judge(reveal(11_000, told=UNSEEN), reveal(11_000, told=UNSEEN, copy="FF000D01")),
                         (["guest's player had gone inside before 2 outdoor NPCs could be shown unposed: FF000D00, FF000D01"], []))
        for name, old, new in (
                ("both outdoors", "player inside 133C6", "player outside 9712"),
                ("both indoors", "outside 9712", "inside 133C6"),
                ("going out", "outside 9712, the player inside 133C6", "inside 133C6, the player outside 9712"),
                ("no cell for the copy", "outside 9712", "nowhere"),
                ("no cell for the player", "inside 133C6", "nowhere"),
                ("a zero cell for the copy", "outside 9712", "outside 0"),
                ("a zero cell for the player", "inside 133C6", "inside 0"),
                ("no previous check told", ", 420 ms when last checked", ""),
                ("a player's copy", "hidden NPC", "hidden player"),
                ("seen before", "hidden NPC", "visible NPC"),
                ("an earlier overdue check", "420 ms when", "1000 ms when"),
                ("no check since its model", "420 ms when", "0 ms when"),
                ("not overdue", "1305 ms after", "999 ms after"),
                ("no details", UNSEEN, "")):
            with self.subTest(name):
                self.assertIn(old, UNSEEN)
                self.assertEqual(self.judge(reveal(11_000, told=UNSEEN.replace(old, new))), ([], ["FF000D00 after pose"]))
        for reason in ("position", "state", "build"):
            with self.subTest(reason):
                self.assertEqual(self.judge(reveal(11_000, reason, UNSEEN)), ([], [f"FF000D00 after {reason}"]))
        # A reveal the log lost leaves the whole count unexplained.
        self.assertEqual(self.judge(reveal(11_000, told=UNSEEN), count=2)[1], ["FF000D00 after pose", "one no longer in the log"])
        outside = reveal(11_000, told=UNSEEN.replace("player inside", "player outside"), copy="FF000D01")
        self.assertEqual(self.judge(reveal(11_000, told=UNSEEN), outside)[1], ["FF000D01 after pose"])

    def test_a_copy_kept_waiting_by_the_engines_file_line_is_noted_and_our_own_delay_still_fails(self):
        good = dict(copy=0xFF000D00, asked=10_100, finished=11_200, ready=11_250, ahead=14, served=20, updates=24, passed_over=1)
        late = reveal(11_010, told=INSIDE)
        self.assertEqual(self.judge(late, waits=[good]), (["guest had 1 late copies ready within a second of their own time, "
                                                           "after waiting in Skyrim's file line: FF000D00 1100 ms"], []))
        self.assertEqual(population.describe_waits([late], [good, dict(good, ready=0)]), [
            "FF000D00 shown at 0 waiting for pose, in place -1010: "
            "asked -910, finished +190, ready +240, 14 ahead, 20 served first, 24 updates, passed over 1 | "
            "asked -910, finished +190, not ready, 14 ahead, 20 served first, 24 updates, passed over 1"])
        for name, waits in (
                ("never asked", ()),
                ("another copy's wait", (dict(good, copy=0xFF000D01),)),
                ("asked after it was shown", (dict(good, asked=11_020),)),
                ("files never came", (dict(good, finished=0, ready=0),)),
                ("never ready", (dict(good, ready=0),)),
                ("ready late after its files", (dict(good, ready=12_150),)),
                ("asked late", (dict(good, asked=10_960),)),
                ("asked twice", (dict(good, finished=10_950), dict(good, asked=10_960))),
                ("skipped in the line", (dict(good, passed_over=3),)),
                ("stuck behind a load that never ends", (dict(good, served=1),)),
                ("waited longer than the loads served before it", (dict(good, updates=26),)),
                ("ready before it was in place", (dict(good, asked=9_000, finished=9_900),))):
            with self.subTest(name):
                self.assertEqual(self.judge(late, waits=waits), ([], ["FF000D00 after pose"]))
        for reason in ("position", "state", "build"):
            with self.subTest(reason):
                self.assertEqual(self.judge(reveal(11_010, reason, INSIDE), waits=[good]), ([], [f"FF000D00 after {reason}"]))


if __name__ == "__main__":
    unittest.main()
