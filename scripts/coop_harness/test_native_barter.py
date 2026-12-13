"""A second real menu press needs the fresh till as well as both player balances."""
import unittest
from dataclasses import replace
from unittest.mock import Mock

from .scenarios.native_barter import Counter, Purse, read


class BarterChecks(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = Purse(2, 90), Purse(0, 100)
        self.before = Counter(self.host, self.guest, self.guest, 4, 4, 100, 500)
        paid = Purse(1, 87)
        self.after = Counter(self.host, paid, paid, 3, 3, 87, 513)

    def test_next_customer_can_pay_a_different_price(self):
        self.assertTrue(self.after.bought_one("guest", self.before))
        after_host = replace(self.after, host=Purse(3, 79), stock=2, copy=2, displayed=79, till=524)
        self.assertTrue(after_host.bought_one("host", self.after))
        self.assertFalse(after_host.bought_one("guest", self.after))

    def test_only_the_customer_pays_and_the_menu_observes_the_transfer(self):
        for changes in (dict(host=Purse(2, 89)), dict(record=self.guest), dict(stock=4), dict(copy=4),
                        dict(displayed=100), dict(till=500), dict(till=526), dict(stock=2, copy=2),
                        dict(guest=self.guest, record=self.guest, displayed=100, till=500)):
            with self.subTest(changes=changes):
                self.assertFalse(replace(self.after, **changes).bought_one("guest", self.before))

    def test_native_till_is_independent_of_the_host_record(self):
        ctx = Mock()
        ctx.menu_flags.return_value = {"player_gold": 87, "merchant_gold": 500}
        ctx.item_count.side_effect = [2, 90, 1, 87, 3, 3]
        ctx.player_command.side_effect = [{"count": 1}, {"count": 87}]
        self.assertEqual(read(ctx, "guest", 73), replace(self.after, till=500))
        ctx.menu_flags.return_value = {"flags": None}
        self.assertIsNone(read(ctx, "guest", 73))
