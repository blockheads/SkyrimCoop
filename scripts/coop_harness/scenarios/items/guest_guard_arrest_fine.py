"""A guard catches the guest stealing and stops the party. The guest picks the fine: each player pays half of it, the
bounty clears on both games and both players are let go together.
"""
from ...actions.theft import guards_chest


# hand-written: the guard must see the guest and not the host before the theft
NAME = "guest-guard-arrest-fine"
TAGS = ("crime", "gate", "items", "known-gap", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/crime:R2", "features/dialogue:R8", "party/the-partys:R6", "party/who-the-player-is:R7", "party/party-payment:R1", "party/party-payment:R4")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with guards_chest(ctx) as guard:
        guard.stock()
        guard.guest_steps_into_view()
        guard.guest_takes_all()
        fine = guard.expect_party_charged()

        guard.expect_dialogue_on_both()
        purses = guard.snapshot_purses()
        guard.guest_picks("fine")
        guard.expect_party_released_by_guard()
        guard.expect_bounty_cleared()
        guard.expect_fine_split(purses, fine)
