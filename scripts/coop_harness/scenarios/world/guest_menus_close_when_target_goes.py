"""The guest's shop closes when the merchant leaves or dies, and the guest can move again."""
from ...actions.menus import merchant


# hand-written: lose the merchant while the guest's real barter menu is open
NAME = "guest-menus-close-when-target-goes"
TAGS = ("menus", "physics", "ui", "v1")
FIXTURE = "baseline"
REQUIREMENTS = ("features/time:R2",)
TESTS = ("test_menu_evidence",)


def run(ctx):
    merchant_leaves(ctx)
    merchant_dies(ctx)


def merchant_leaves(ctx):
    with merchant(ctx) as trader, trader.shop("guest") as shop:
        trader.leaves_guest()
        shop.expect_closed()
        shop.expect_input_back()


def merchant_dies(ctx):
    with merchant(ctx) as trader, trader.shop("guest") as shop:
        trader.dies()
        shop.expect_closed()
        shop.expect_input_back()
