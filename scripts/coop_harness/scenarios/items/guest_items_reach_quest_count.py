"""A quest that gathers Nightshade counts what both players carry, and counts down as each drops its own."""
from ...actions.party_items import inguns_nightshade


# hand-written: the count must tell the guest's alone from both players' together, which needs this order of finds
NAME = "guest-items-reach-quest-count"
TAGS = ("inventory", "known-gap", "party-items", "quest")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R4", "party/who-the-player-is:R1", "features/items:E5")
TESTS = ("test_party_items", "test_item_evidence")


def run(ctx):
    with inguns_nightshade(ctx) as nightshade:
        nightshade.find("guest")
        nightshade.expect_counted(host=0, guest=1)
        nightshade.find("host")
        nightshade.expect_counted(host=1, guest=1)

        nightshade.drop("guest")
        nightshade.expect_counted(host=1, guest=0)
        nightshade.drop("host")
        nightshade.expect_counted(host=0, guest=0)
