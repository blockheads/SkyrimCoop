"""The guest gives Valdr a potion, and he is healed for the whole party.

Alvor's supplies go the other way: the guest takes a sweet roll from him. Only the guest sees the gift menu.
"""
from ...actions.native_quests import alvor_offers_supplies, wounded_valdr
from ...registry import Round


# hand-written: the gift menu holds the host's script until the guest chooses, which a recording does not show
NAME = "native-gift"
TAGS = ("dialogue", "inventory", "quest")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("features/dialogue:R5", "party/each-players-own:R8", "party/the-partys:R1", "party/who-the-player-is:R2", "general/once:R1", "party/each-players-own:R3", "general/same-on-every-game:R2")
TESTS = ("test_native_followers", "test_native_quests", "test_story_evidence")


def run(ctx):
    with wounded_valdr(ctx) as valdr:
        valdr.guest_offers_potion()
        valdr.expect_menu_only_for_guest()
        valdr.expect_still_wounded()
        valdr.guest_gives_potion()
        valdr.expect_healed_by_one_potion()


def supplies(ctx):
    """The guest asks Alvor for supplies and takes a sweet roll he got after the guest joined."""
    with alvor_offers_supplies(ctx) as alvor:
        alvor.guest_asks()
        alvor.expect_menu_only_for_guest()
        alvor.expect_stock_unchanged()
        alvor.guest_takes_sweetroll()
        alvor.expect_one_sweetroll_moved()


ROUNDS = (Round("native-gift-supplies", supplies, "loaded", cell="QASmoke"),)
