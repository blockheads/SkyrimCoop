"""The two native clocks must describe a single running image and one held fade."""
import unittest

from .checks import Missing, images
from .common import FADE_TO_BLACK_IMOD


def effects(age, held=0.25):
    return [dict(form=images.HOLD, strength=held, animated=False),
            dict(form=images.SEQUENCE, strength=0.1000000015, animated=True, elapsed=age, duration=165)]


def counters(entries=0, chunks=0):
    rows = {"session pump us": dict(count=23)}
    if entries:
        rows["sent NotifyEntry bytes"] = dict(count=entries)
    if chunks:
        rows["sent NotifySaveChunk bytes"] = dict(count=chunks)
    return dict(counters=rows)


class NativeImages(unittest.TestCase):
    def test_only_the_transfer_window_distinguishes_replacement_from_live_playback(self):
        self.assertEqual(images.sent(counters()), (0, 0))
        self.assertEqual(images.sent(counters(2, 1)), (2, 1))
        for row in ({}, dict(counters={}), counters(True, 1)):
            with self.subTest(row=row), self.assertRaises(Missing):
                images.sent(row)
        self.assertFalse(images.transfer(dict(entries=2, chunks=1)))
        for entries, chunks in ((1, 1), (2, 0), (3, 2)):
            self.assertTrue(images.transfer(dict(entries=entries, chunks=chunks)))

    def test_replayed_fade_is_visible_immediately_and_removal_requires_both_games(self):
        self.assertTrue(images.replay([dict(form=FADE_TO_BLACK_IMOD)], FADE_TO_BLACK_IMOD))
        self.assertFalse(images.replay(effects(4), FADE_TO_BLACK_IMOD))
        self.assertEqual(len(images.cleared(dict(host=effects(6), guest=effects(7)))), 4)
        self.assertFalse(images.cleared(dict(host=[], guest=[])))
        with self.assertRaises(Missing):
            images.cleared(dict(host=[]))

    def test_a_new_load_has_the_original_strength_and_just_one_of_each_survivor(self):
        hold, active = effects(5, held=0.1)
        saved = dict(before=3, number=4, images=[hold, active])
        self.assertFalse(images.restored(saved))
        self.assertTrue(images.restored(dict(saved, number=3)))
        for rows in ([active], [hold, hold], [hold, active, hold], [dict(hold, strength=0.25), active]):
            with self.subTest(rows=rows):
                self.assertTrue(images.restored(dict(saved, images=rows)))

    def test_both_live_clocks_advance_after_replacement_and_stay_aligned_on_every_sample(self):
        pair = dict(host=effects(6), guest=effects(5.5), initial=4, first=5.5)
        self.assertFalse(images.alignment(pair))
        self.assertTrue(images.progress(pair))
        self.assertFalse(images.progress(dict(pair, host=effects(7.6), guest=effects(7.5))))
        self.assertEqual(len(images.alignment(dict(pair, host=effects(3, 0.1), guest=effects(4, 0.1)))), 4)
        with self.assertRaisesRegex(Missing, "elapsed"):
            images.alignment(dict(pair, host=effects(None)))

    def test_missing_duplicate_and_finished_instances_are_not_alignment(self):
        hold = dict(form=images.HOLD, animated=False, strength=0.25)
        active = dict(form=images.SEQUENCE, animated=True, duration=165, elapsed=23.5, strength=0.1000000015)
        self.assertEqual(images.age([hold, active], 0.25), 23.5)
        self.assertEqual(images.age([active, hold], 0.25), 23.5)
        self.assertIsNone(images.age([dict(hold, strength=0.1), active], 0.25))
        self.assertIsNone(images.age([hold, dict(active, strength=0.25)], 0.25))
        for rows in ([hold], [active], [hold, active, active], [active, hold, hold],
                     [hold, active, dict(form=FADE_TO_BLACK_IMOD)],
                     [dict(hold, animated=True), active], [hold, dict(active, elapsed=166)],
                     [hold, dict(active, elapsed=0)]):
            with self.subTest(rows=rows):
                self.assertIsNone(images.age(rows, 0.25))
