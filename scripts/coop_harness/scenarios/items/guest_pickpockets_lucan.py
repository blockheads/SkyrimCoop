"""The guest picks Lucan's pocket. Uncaught, one sweet roll moves to the guest on both games and nobody is charged.
Caught, the guest gets nothing and the party gets a bounty on both games.
"""
from ...actions.pickpocket import lucans_pockets


# recorded: 20261108-233517-guest-pickpockets-lucan.jsonl, 10 calls (scripts/check_scenarios.py)
NAME = "guest-pickpockets-lucan"
TAGS = ("crime", "items")
FIXTURE = "baseline"
REQUIREMENTS = ("general/once:R1", "general/own-game-first:R3", "features/crime:R1", "party/the-partys:R6")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with lucans_pockets(ctx) as lucan:
        pockets = lucan.snapshot()
        lucan.guest_picks(caught=False)
        lucan.expect_taken(pockets, 1)
        lucan.expect_guest_inventory_matches()
        lucan.expect_no_charge()

        pockets = lucan.snapshot()
        lucan.guest_picks(caught=True)
        lucan.expect_party_charged(seconds=5)
        lucan.expect_taken(pockets, 0)
