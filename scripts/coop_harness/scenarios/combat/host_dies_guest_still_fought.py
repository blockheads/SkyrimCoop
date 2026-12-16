"""Orgnar fights both players in his inn. The host dies and he turns to the guest. The host stays down while the guest
fights on and comes back once the fight is over."""
from ...actions.party_aggro import (
    expect_fights_both, expect_guest_fights_on, expect_host_returns, host_dies, orgnar_between_players,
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
        host_dies(ctx)
        expect_guest_fights_on(orgnar)
        orgnar.leaves_the_fight()
        expect_host_returns(ctx)
