import unittest

from .scenarios.native_followers import agreed, beside


class NativeFollowers(unittest.TestCase):
    def setUp(self):
        self.forms = {"host": 0xFF001223, "guest": 0xFF000009}
        shared = dict(ready=True, member=True, waiting=False, subject=234, life=3, leader=91)
        self.rows = {
            "host": dict(shared, player=90, human=self.forms["host"], teammate=True, wait_value=0, following=397),
            "guest": dict(shared, player=91),
        }

    def test_requires_native_target_and_both_copies_of_the_same_life(self):
        self.assertTrue(agreed(self.rows, self.forms, "human", "guest", 397))
        self.assertFalse(agreed(self.rows, self.forms, "human", "guest", 14))
        self.rows["guest"]["life"] += 1
        self.assertFalse(agreed(self.rows, self.forms, "human", "guest", 397))

    def test_wait_and_dismiss_are_distinct(self):
        for row in self.rows.values():
            row.update(leader=0, waiting=True)
        self.assertFalse(agreed(self.rows, self.forms, "human", None, None, waiting=True))
        self.rows["host"]["wait_value"] = 1
        self.assertTrue(agreed(self.rows, self.forms, "human", None, None, waiting=True))
        for row in self.rows.values():
            row.update(member=False, waiting=False)
        self.assertFalse(agreed(self.rows, self.forms, "human", None, None, dismissed=True))
        self.rows["host"].update(teammate=False, human=0)
        self.assertTrue(agreed(self.rows, self.forms, "human", None, None, dismissed=True))

    def test_idle_requires_the_actual_live_leader_beside_the_host_original(self):
        owner = dict(subject=234, position=[1, 2, 3], model=True, root=[1, 2, 3], dead=False, mode="local")
        guest = dict(owner, subject=91, mode="copy")
        self.assertTrue(beside([owner, guest], 234, 91))
        self.assertFalse(beside([owner, guest], 234, 90))
        self.assertFalse(beside([owner, guest, guest], 234, 91))
        guest["position"] = [900, 2, 3]
        self.assertFalse(beside([owner, guest], 234, 91))
