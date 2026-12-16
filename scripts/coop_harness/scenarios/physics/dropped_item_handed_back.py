"""A player's own dropped dagger stays one player's, even while a quest about the drop holds it.

Orgnar hands it back to the host, or the guest picks it up first. The other player never gets one.
"""
from ...actions.bystander import orgnar_notices_drops


# hand-written: played through the MCP first (2026-12-06). Orgnar is held still so the guest's pickup comes first
NAME = "dropped-item-handed-back"
TAGS = ("drops", "inventory", "party-items", "quest")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R4", "party/each-players-own:R3", "features/items:E6")
TESTS = ("test_party_items", "test_item_evidence")


def run(ctx):
    orgnar_returns_it(ctx)
    guest_takes_it(ctx)


def orgnar_returns_it(ctx):
    with orgnar_notices_drops(ctx) as orgnar:
        orgnar.host_drops_dagger()
        orgnar.expect_handed_back()
        orgnar.expect_owner("host")


def guest_takes_it(ctx):
    with orgnar_notices_drops(ctx) as orgnar:
        orgnar.host_drops_dagger()
        orgnar.stands_still()
        orgnar.guest_picks_it_up()
        orgnar.expect_owner("guest")
