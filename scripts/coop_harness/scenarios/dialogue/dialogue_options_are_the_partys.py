"""Lucan asks about his claw. Both menus list the answer of the guest who carries it and that of the host who does not.

The guest picks its own answer, Lucan says that one, and the claw leaves the guest's bag.
"""
from ...actions.claw_talk import lucan_awaits_claw
from ...common import CLAW_TOPIC, LUCAN_TROUBLE_TOPIC


# hand-written: the quest starts at Lucan's question, with the claw in one bag only
NAME = "dialogue-options-are-the-partys"
TAGS = ("dialogue", "gate", "quests")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R3", "features/dialogue:R4", "party/who-the-player-is:R2", "party/who-the-player-is:R4")
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    with lucan_awaits_claw(ctx) as lucan:
        lucan.guest.talks()
        lucan.host.talks()
        lucan.guest.picks(LUCAN_TROUBLE_TOPIC)
        found, _ = lucan.expect_both_answers()
        lucan.guest.picks(CLAW_TOPIC, found)
        lucan.expect_says(found)
        lucan.expect_claw_handed_in()
