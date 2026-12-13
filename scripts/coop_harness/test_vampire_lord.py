"""Synthetic harness observations for the optional Dawnguard scene."""
import unittest
from unittest.mock import Mock

from .scenarios import vampire_lord as lord


ORIGINAL = {"host": 0x13746, "guest": 0x13740}


def sample(state=None):
    def actor(name, spot):
        return dict(visible=True, cell=lord.native_pairs.HALL, position=spot, race=ORIGINAL[name], worn=[])

    host = dict(actor("host", lord.OBSERVER), stage=None, levitation=0)
    guest = dict(actor("guest", lord.STAGE), stage=None, levitation=0)
    copy = dict(actor("guest", lord.STAGE), view={"on_screen": True})
    if state:
        hover = state == lord.HOVER
        guest.update(stage=10, levitation=2 if hover else 1)
        for row in (guest, copy):
            row.update(race=lord.LORD, worn=[lord.GARMENT], states=[state], foot=7002 if hover else 6984)
    return dict(host=host, guest=guest, copy=copy)


class VampireLord(unittest.TestCase):
    def test_follows_the_guest_through_replacement_without_guessing_by_race(self):
        actor = dict(role="copy", player=True, mod={"session_id": (1 << 32) | 2})
        host = {"world": {"20": {}, "101": actor, "102": dict(actor, player=False),
                          "103": dict(actor, mod={"session_id": (1 << 32) | 3})}}
        self.assertEqual(lord.guest_copy(host, 2), 101)
        host["world"]["104"] = actor
        self.assertIsNone(lord.guest_copy(host, 2))
        del host["world"]["101"]
        self.assertEqual(lord.guest_copy(host, 2), 104)

    def test_wait_for_a_complete_vm_read_after_the_transform_event(self):
        game = Mock()
        waiting = {"frames": ["Utility.Wait", "DLC1VampireTransformVisual.OnEffectStart"]}
        game.rpc.side_effect = [dict(ok=False), dict(ok=True, truncated=True, stacks=[]),
                                dict(ok=True, truncated=False, stacks=[waiting]),
                                dict(ok=True, truncated=False, stacks=[])]
        self.assertFalse(lord.visual_finished(game))
        self.assertFalse(lord.visual_finished(game))
        self.assertFalse(lord.visual_finished(game))
        self.assertTrue(lord.visual_finished(game))

    def test_race_and_naked_skin_do_not_prove_clothing(self):
        rows = sample(lord.GROUND)
        self.assertTrue(lord.matches(rows, ORIGINAL, lord.GROUND))
        for who, change in (("guest", dict(worn=[])), ("copy", dict(worn=[0x020023F5])),
                            ("copy", dict(view={"on_screen": False})), ("host", dict(stage=10))):
            with self.subTest(who=who, change=change):
                rows = sample(lord.GROUND)
                rows[who].update(change)
                self.assertFalse(lord.matches(rows, ORIGINAL, lord.GROUND))

    def test_active_hover_and_foot_lift_are_both_required(self):
        ground = sample(lord.GROUND)
        rows = sample(lord.HOVER)
        self.assertTrue(lord.matches(rows, ORIGINAL, lord.HOVER, ground))
        game = Mock()
        game.rpc.side_effect = [
            {"machines": [dict(name="H2HBehavior", active=False, state=lord.HOVER),
                          dict(name="H2HBehavior", active=True, state=lord.GROUND, template_state=lord.HOVER)]},
            {"nodes": [dict(name="NPC L Foot [Lft ]", drawn=True, world=[700, 2048, 7002])]}]
        rows["copy"].update(lord.pose(game, 104))
        self.assertEqual(rows["copy"]["states"], [lord.GROUND])
        self.assertFalse(lord.matches(rows, ORIGINAL, lord.HOVER, ground))
        rows = sample(lord.HOVER)
        rows["copy"]["position"] = (700, 2048, 6996)  # The entire actor went up by 18.
        self.assertFalse(lord.matches(rows, ORIGINAL, lord.HOVER, ground))

    def test_both_return_to_the_original_guest_race_without_the_garment(self):
        self.assertTrue(lord.matches(sample(), ORIGINAL))
        for who, change in (("guest", dict(stage=100)), ("copy", dict(race=ORIGINAL["host"])),
                            ("copy", dict(worn=[lord.GARMENT])), ("host", dict(levitation=2))):
            with self.subTest(who=who, change=change):
                rows = sample()
                rows[who].update(change)
                self.assertFalse(lord.matches(rows, ORIGINAL))
