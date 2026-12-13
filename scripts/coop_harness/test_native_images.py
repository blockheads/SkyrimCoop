"""The two native clocks must describe a single running image and one held fade."""
import unittest
from unittest.mock import Mock

from .common import FADE_TO_BLACK_IMOD
from .registrations import register_flows
from .registry import Registry
from .runner import Runner
from .scenarios import native_images as images


class NativeImages(unittest.TestCase):
    def test_loaded_check_is_explicit_only(self):
        runner = Runner()
        runner.registry = Registry()
        register_flows(runner.registry)
        name = "native-images"
        self.assertEqual(runner.registry[name].fixture, "loaded")
        self.assertNotIn(name, runner.scenario_names([], "scripts"))
        self.assertEqual(runner.scenario_names([name], None), [name])

    def test_a_late_replacement_cannot_pass_as_a_restored_instance(self):
        ctx = Mock(failure=ValueError)
        counts = {"session pump us": {"count": 1}, "sent NotifyEntry bytes": {"count": 6},
                  "sent NotifySaveChunk bytes": {"count": 71}}
        ctx.player_command.return_value = {"counters": counts}
        before = images.sent(ctx)
        self.assertFalse(images.transferring(ctx, before))
        counts["sent NotifyEntry bytes"]["count"] += 2
        counts["sent NotifySaveChunk bytes"]["count"] += 1
        self.assertTrue(images.transferring(ctx, before))
        counts["sent NotifyEntry bytes"]["count"] += 1
        with self.assertRaisesRegex(ValueError, "Missed the image transfer window"):
            images.transferring(ctx, before)
        ctx.player_command.assert_called_with("host", {"cmd": "counters", "reset": False})

    def test_a_short_fade_replayed_at_admission_cannot_age_out_of_the_check(self):
        ctx = Mock(failure=ValueError)
        active = [dict(form=form, strength=0.1) for form in (images.SEQUENCE, images.HOLD)]
        saved = {"number": 4, "images": active}
        ctx.screen.side_effect = [{"last_load": saved, "images": active + [dict(form=FADE_TO_BLACK_IMOD)]},
                                  {"last_load": saved, "images": active}]
        with self.assertRaisesRegex(ValueError, "expired"):
            images.restored(ctx, 3)
        ctx.screen.assert_called_once_with("guest")

    def test_the_guest_must_load_the_old_strength_before_receiving_the_replacement(self):
        ctx = Mock(failure=ValueError)
        hold = dict(form=images.HOLD, strength=0.1)
        active = dict(form=images.SEQUENCE, strength=0.1)
        saved = {"number": 4, "images": [hold, active]}
        ctx.screen.return_value = {"last_load": saved, "images": []}
        self.assertEqual(images.restored(ctx, 3), [hold, active])
        with self.assertRaises(ValueError):
            images.restored(ctx, 4)
        for rows in ([active], [hold, hold], [hold, active, hold], [dict(hold, strength=0.25), active]):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                saved["images"] = rows
                images.restored(ctx, 3)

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
