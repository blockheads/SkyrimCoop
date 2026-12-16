"""Orgnar catches the guest picking the lock of his chest. The party gets one bounty on both games, however often the
guest goes on trying, and a theft nobody sees costs nothing.
"""
from ...actions.theft import orgnars_chest


# hand-written: the lock menu's look for witnesses is asked directly, since a pick breaks at random
NAME = "guest-lockpick-party-alarm"
TAGS = ("crime", "items", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/crime:R1", "features/crime:E6", "general/once:R1", "party/the-partys:R6")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with orgnars_chest(ctx) as chest:
        chest.guest_steps_into_view()
        with chest.guest_at_lock():
            chest.guest_tries_lock()
            chest.expect_party_charged()
            chest.expect_next_try_caught()
            chest.guest_tries_lock()
            chest.expect_no_second_charge()

        chest.expect_unlocked_for_guest()
        with chest.nobody_detecting():
            chest.stock()
            chest.guest_takes_all()
            chest.expect_no_charge()
