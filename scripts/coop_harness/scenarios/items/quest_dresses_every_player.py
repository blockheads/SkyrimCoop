"""A quest that puts clothes on its player dresses both players, and each owns its own set.

Alternate Start's ship to Solitude gives the player fine clothes, boots and a hat.
"""
from ...actions.rewards import alternate_start


# recorded: 20261123-234044-quest-dresses-every-player.jsonl, 11 calls (scripts/check_scenarios.py); edited: the arrival at the docks and the return dropped (not this flow's point)
NAME = "quest-dresses-every-player"
TAGS = ("items", "mods", "party-items", "restart")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R4", "features/items:E12")
TESTS = ("test_party_items", "test_item_evidence")


def run(ctx):
    with alternate_start(ctx) as start:
        start.host_boards_the_ship()
        start.expect_everyone_dressed()
        start.expect_one_of_each_for_everyone()
