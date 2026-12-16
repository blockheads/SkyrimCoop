"""A quest's item is everyone's: found, dropped, sold, bought back or taken by a script, it is so for both players.

Only the player who sells it gets the gold, and only the one who buys it back pays.
"""
from ...actions.party_items import BUCKET, belethors_counter, golden_claw, quest_item
from ...common import IRON_SWORD


# recorded: 20261204-203745-party-item-removed-by-script.jsonl, 5 calls (scripts/check_scenarios.py)
# hand-written: recover the same bucket before RemoveItem, then trade an alias sword at Belethor's counter
NAME = "alias-item-guest-drops"
TAGS = ("drops", "inventory", "menus", "party-items", "quest")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R4", "features/items:E4", "general/same-on-every-game:R1", "party/each-players-own:R4")
TESTS = ("test_party_items", "test_item_evidence")


def run(ctx):
    with golden_claw(ctx) as claw:
        claw.pick_up("guest")
        claw.expect_everyone_carries_one()
        claw.expect_still_one_each()

    with quest_item(ctx, BUCKET) as bucket:
        guest_drops_and_finds_it_again(bucket)
        bucket.remove_by_base()

    with quest_item(ctx, IRON_SWORD) as sword:
        guest_drops_and_finds_it_again(sword)
        guest_sells_and_host_buys_back(ctx, sword)
        sword.script_takes()
        sword.expect_nobody_carries_one()


def guest_drops_and_finds_it_again(item):
    item.pick_up("guest")
    item.expect_everyone_carries_one()
    item.drop("guest")
    item.expect_nobody_carries_one()
    item.expect_original_on_the_floor()
    item.pick_up("guest")
    item.expect_everyone_carries_one()


def guest_sells_and_host_buys_back(ctx, sword):
    with belethors_counter(ctx) as counter:
        with counter.open("guest") as guest:
            price = guest.sell_sword()
            sword.expect_nobody_carries_one()
            counter.expect_purse_change(guest=price, host=0)

        with counter.open("host") as host:
            price = host.buy_sword()
            sword.expect_everyone_carries_one()
            counter.expect_purse_change(guest=0, host=-price)
            host.expect_sword_left_stock()
