"""The guest joins again in iron armor and swaps it for hide in the inventory menu.

Both games show the iron armor after the join and the hide armor from the swap on.
"""
from ...actions.equipment import HIDE_ARMOR, IRON_ARMOR, guest_in_iron_armor


# hand-written: a playtest's swap, through the real menu and past the next periodic worn snapshot
NAME = "guest-swaps-armor-after-join"
TAGS = ("copies", "inventory", "join")
FIXTURE = "baseline"
REQUIREMENTS = ("general/arriving-later:R1", "features/items:E16", "general/same-on-every-game:R4")
TESTS = ("test_item_evidence",)


def run(ctx):
    with guest_in_iron_armor(ctx) as guest:
        guest.leave_and_join_again()
        guest.expect_worn(IRON_ARMOR)

        guest.give(HIDE_ARMOR)
        guest.equip_from_inventory(HIDE_ARMOR, instead_of=IRON_ARMOR)
        guest.expect_worn(HIDE_ARMOR, instead_of=IRON_ARMOR)
        guest.expect_stays_worn(HIDE_ARMOR, instead_of=IRON_ARMOR)
