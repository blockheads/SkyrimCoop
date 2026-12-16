"""A guard catches the guest stealing and stops the party. The guest picks jail: both players land in one Whiterun cell,
and serving the sentence lets both out with the bounty cleared.
"""
from ...actions.theft import guards_chest


# hand-written: the guard must see the guest and not the host before the theft
NAME = "guest-guard-arrest-jail"
TAGS = ("crime", "items", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/crime:R2", "features/dialogue:R8", "features/travel:R1", "party/who-the-player-is:R7")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with guards_chest(ctx) as guard:
        guard.stock()
        guard.guest_steps_into_view()
        guard.guest_takes_all()
        guard.expect_party_charged()

        guard.expect_dialogue_on_both()
        guard.guest_picks("jail")
        guard.expect_party_in_jail()

        guard.party_serves_sentence()
        guard.expect_party_released()
        guard.expect_bounty_cleared()
