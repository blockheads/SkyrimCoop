"""Orgnar fights both players in his inn, and Delphine may join him. Both hit him, the host more. The host dies and he
turns to the guest. The host stays down while the guest fights on and comes back once nobody fights."""
from ...actions.party_aggro import (
    both_strike_back, expect_fights_both, expect_guest_fights_on, expect_host_returns, host_dies,
    innkeepers_stop_fighting, orgnar_between_players,
)


# hand-written: the guest's copy has a new form each boot, which a recording would have kept
NAME = "host-dies-guest-still-fought"
TAGS = ("combat", "death", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("party/the-partys:R7", "features/combat:R1", "features/respawn:R1", "features/death:R1")
TESTS = ("test_magic_evidence",)


def run(ctx):
    with orgnar_between_players(ctx) as orgnar:
        expect_fights_both(orgnar)
        both_strike_back(orgnar)
        host_dies(ctx)
        expect_guest_fights_on(orgnar)
        innkeepers_stop_fighting(ctx)
        expect_host_returns(ctx)
