"""The guest empties Orgnar's chest in his sight, and the party is charged on both games. Paying the fine costs each
player half, takes back the stolen sweet rolls and leaves the guest its own.

The same theft with nobody looking costs nothing.
"""
from ...actions.theft import orgnars_chest


# hand-written: the witness has to see the guest and not the host, which only staging proves before the theft
NAME = "guest-container-theft-and-fine"
TAGS = ("crime", "items", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/crime:R1", "features/items:E2", "party/the-partys:R6", "features/crime:R2", "party/party-payment:R1")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with orgnars_chest(ctx) as chest:
        chest.give_guest_own_roll()
        seen_theft_is_fined(chest)
        with chest.nobody_detecting():
            unseen_theft_is_free(chest)


def seen_theft_is_fined(chest):
    chest.stock()
    chest.guest_steps_into_view()
    chest.guest_takes_all()
    fine = chest.expect_party_charged()
    chest.expect_both_are_criminals()

    purses = chest.snapshot_purses()
    chest.guest_pays_fine()
    chest.expect_bounty_cleared()
    chest.expect_guest_rolls(stolen=0)
    chest.expect_fine_split(purses, fine)


def unseen_theft_is_free(chest):
    chest.stock()
    chest.return_to_chest()
    chest.guest_takes_all()
    chest.expect_no_charge()
