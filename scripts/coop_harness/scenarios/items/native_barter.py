"""Both players keep Belethor's shop open as they take turns buying sweet rolls at their own prices.

A host script then takes a sword off Belethor, and the guest's open list drops it.
"""
from ...actions.barter import BLADE, belethors_shop
from ...common import SWEETROLL


# recorded: 20261123-094323-guest-barter-follows-merchant-stock.jsonl, 8 calls, tidied: the spawn's ids, waits for state (scripts/check_scenarios.py)
NAME = "native-barter"
TAGS = ("barter", "inventory", "items", "menus")
FIXTURE = "loaded"
CELL = "WhiterunBelethorsGeneralGoods"
REQUIREMENTS = ("party/each-players-own:R4", "party/each-players-own:R3", "features/items:R1", "general/same-on-every-game:R1", "features/items:E8", "general/same-on-every-game:R2")
TESTS = ("test_native_barter",)


def run(ctx):
    with belethors_shop(ctx, higher_speech="host") as shop:
        shop.host.open_menu()
        shop.guest.open_menu()
        for buyer in (shop.guest, shop.guest, shop.host, shop.guest):
            before = shop.snapshot()
            price = buyer.buy_one(SWEETROLL)
            shop.expect_purchase(before, buyer=buyer, item=SWEETROLL, price=price)
            shop.expect_both_menus_open()
        shop.expect_lower_price_for(shop.host)

        shop.guest.browse("Weapons")
        shop.guest.expect_listed(BLADE)
        shop.script_takes_blade()
        shop.expect_blade_gone()
        shop.guest.expect_not_listed(BLADE)
