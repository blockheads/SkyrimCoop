"""The guest empties Arvel's pockets: the Golden Claw and his journal are both players', marked as quest items.

Finding the claw moves the quest on in both journals.
"""
from ...actions.party_items import arvel_with_the_claw


# recorded: 20261127-184708-golden-claw-party-tag.jsonl, 11 calls (scripts/check_scenarios.py)
NAME = "golden-claw-party-tag"
TAGS = ("container-transfer", "inventory", "late-save", "party-items", "quest", "quests")
FIXTURE = "saved-story"
SAVE = "LateOutsideHelgen"
REQUIREMENTS = ("party/the-partys:R4", "features/items:E4")
TESTS = ("test_party_items", "test_item_evidence")


def run(ctx):
    with arvel_with_the_claw(ctx) as arvel:
        arvel.host_kills_him()
        arvel.guest_takes_everything()
        arvel.expect_claw_found_in_both_journals()
        arvel.expect_everyone_carries_the_claw()
        arvel.expect_everyone_carries_the_journal()
