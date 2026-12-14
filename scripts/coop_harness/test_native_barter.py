"""Both menus, actual holders, and both players have to agree after each purchase."""
import json
import tempfile
import unittest
from dataclasses import asdict, replace
from pathlib import Path
from unittest.mock import Mock, call, patch

from .checks.barter import Counter, Menu, Purse, Stock, price_problems, purchase, ready
from .errors import Inconclusive, TestFailure as Failure
from .scenarios import native_barter as barter


def counter(host, guest, rolls, gold):
    stock = Stock(Purse(rolls, 0), 642, Purse(0, gold))
    return Counter(host, guest, guest, stock, stock, Menu(host.gold, gold), Menu(guest.gold, gold))


class BarterChecks(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = Purse(2, 90), Purse(0, 100)
        self.before = counter(self.host, self.guest, 4, 500)
        self.after = counter(self.host, Purse(1, 87), 3, 513)

    def test_next_customer_can_pay_a_different_price(self):
        self.assertFalse(purchase("guest", self.before, self.after, 13))
        host = counter(Purse(3, 79), self.after.guest, 2, 524)
        self.assertFalse(purchase("host", self.after, host, 11))
        self.assertTrue(purchase("guest", self.after, host, 11))
        self.assertIn("host paid 11, expected 13", purchase("host", self.after, host, 13))

    def test_shared_price_would_hide_a_purchase_using_the_wrong_characters_speech(self):
        receipts = [dict(buyer=who, price=6) for who in barter.BUYERS]
        self.assertTrue(price_problems(receipts))
        receipts[2]["price"] = 4
        self.assertFalse(price_problems(receipts))

    def test_matching_negative_tills_are_not_a_ready_shop(self):
        bad = counter(self.host, self.guest, 4, -1)
        self.assertIn("host negative till -1", ready(bad, 4, None))

    def test_only_the_customer_pays_and_both_menus_observe_the_transfer(self):
        for changes in (dict(host=Purse(2, 89)), dict(record=self.guest), dict(stock=self.before.stock),
                        dict(copy=self.before.copy), dict(host_menu=self.before.host_menu),
                        dict(guest_menu=Menu(100, 513)), dict(guest_menu=Menu(87, 500)), dict(guest_menu=Menu(87, 526)),
                        dict(guest=self.guest, record=self.guest, guest_menu=self.before.guest_menu)):
            with self.subTest(changes=changes):
                self.assertTrue(purchase("guest", self.before, replace(self.after, **changes), 13))
        two = counter(self.host, self.after.guest, 2, 513)
        self.assertTrue(purchase("guest", self.before, two, 13))
        self.assertTrue(purchase("guest", self.before, self.before, 13))

    def test_both_menus_can_agree_on_a_payment_that_never_reached_the_chest(self):
        wrong = Stock(Purse(3, 13), 642, Purse(0, 500))
        row = replace(self.after, stock=wrong, copy=wrong)
        self.assertEqual(purchase("guest", self.before, row, 13), ["chest gold 500, expected 513"])
        self.assertIn("stock before next press", " ".join(ready(row, 4, self.after)))

    def test_stock_in_either_holder_counts(self):
        stock = Stock(Purse(3, 0), 642, Purse(1, 500))
        before = replace(self.before, stock=stock, copy=stock)
        self.assertFalse(ready(before, 3, None))
        self.assertFalse(purchase("guest", before, self.after, 13))

    def test_native_tills_are_independent_of_the_host_record_and_chest(self):
        ctx = Mock(failure=Failure)
        flags = [dict(ok=True, flags=0, player_gold=n, merchant_gold=500) for n in (90, 87)]
        ctx.item_count.side_effect = [2, 90, 1, 87]
        shop = dict(ok=True, count=3, gold=0, chest=642, stored=0, stored_gold=513)
        ctx.game.return_value.rpc.side_effect = [*flags, dict(ok=True, count=1), dict(ok=True, count=87), shop, shop]
        expected = replace(self.after, host_menu=Menu(90, 500), guest_menu=Menu(87, 500))
        self.assertEqual(barter.read(ctx, 73), expected)
        self.assertEqual(ctx.game.call_args_list, [call("host"), call("guest"), call("host"), call("host"),
                                                   call("host"), call("guest")])

    def test_menu_closed_is_a_failure_but_malformed_counts_are_inconclusive(self):
        ctx = Mock(failure=Failure)
        ctx.game.return_value.rpc.return_value = {"ok": True, "flags": None}
        with self.assertRaisesRegex(Failure, "host.*barter closed"):
            barter.read(ctx, 73)
        ctx.game.return_value.rpc.return_value = {"ok": True, "flags": 0, "player_gold": True, "merchant_gold": 500}
        with self.assertRaises(Inconclusive):
            barter.read(ctx, 73)

    def test_busy_frame_retries_only_the_read_after_a_press(self):
        receipt = dict(number=1, buyer="guest", pressed=True)
        ctx = Mock()
        ctx.wait_for.side_effect = lambda label, observe, timeout, **kwargs: observe() or observe()
        with patch.object(barter, "read", side_effect=[Inconclusive("busy"), self.after]):
            row = barter.wait_for_counter(ctx, 73, receipt, "after", lambda r: purchase("guest", self.before, r, 13))
        self.assertEqual(row, self.after)
        self.assertEqual(receipt["after"]["last_gap"], "busy")
        ctx.tap_key.assert_not_called()

    def test_refresh_keeps_the_last_timely_reading_if_a_late_reply_finally_agrees(self):
        receipt = dict(number=1, buyer="guest", pressed=True)
        ctx = Mock()
        stale = replace(self.after, host_menu=self.before.host_menu)

        def two_reads(label, observe, timeout, *, explain):
            self.assertEqual(timeout, 2)
            self.assertIsNone(observe())
            self.assertIsNone(observe())
            raise Failure(explain())

        ctx.wait_for.side_effect = two_reads
        with (patch.object(barter, "read", side_effect=[stale, self.after]),
              patch.object(barter, "monotonic", side_effect=[10, 10.25, 13]),
              self.assertRaisesRegex(Inconclusive, "counter reply.*host till 500, expected 513")):
            barter.wait_for_counter(ctx, 73, receipt, "after", lambda row: purchase("guest", self.before, row, 13))
        after = receipt["after"]
        self.assertEqual(after["reading"], asdict(stale))
        self.assertEqual(after["seconds"], 0.25)
        self.assertIn("3.00", after["last_gap"])
        ctx.tap_key.assert_not_called()

    def test_last_read_missing_leaves_the_earlier_till_unconfirmed(self):
        ctx = Mock()
        receipt = dict(number=2, buyer="guest")

        def two_reads(label, poll, timeout, *, explain):
            self.assertIsNone(poll())
            self.assertIsNone(poll())
            raise Failure(explain())

        ctx.wait_for.side_effect = two_reads
        with (patch.object(barter, "read", side_effect=[self.before, Inconclusive("no reply")]),
              self.assertRaisesRegex(Inconclusive, "no reply.*stale")):
            barter.wait_for_counter(ctx, 73, receipt, "after", lambda row: ["stale till"])
        self.assertEqual(receipt["after"]["reading"], asdict(self.before))

    def run_sales(self, rows, *, stuck=False):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.ctx = ctx = Mock(failure=Failure, run_dir=Path(folder.name), cleanup_errors=[])
        self.evidence = ctx.run_dir / "purchases.json"
        ctx.menus.return_value = [barter.MENU] if stuck else []

        def card(who, menu, field):
            if field.endswith(".name"):
                return "Sweet Roll"
            if field.endswith(".value"):
                return 11 if who == "host" else 13
            return False

        def once(label, observe, timeout, *, explain=None):
            if result := observe():
                return result
            raise Failure(explain() if explain else label)

        ctx.menu_var.side_effect = card
        ctx.wait_for.side_effect = once
        with (patch.object(barter, "prepare_shop", return_value=(73, "Sweet Roll", 4)),
              patch.object(barter, "open_food") as menus, patch.object(barter, "read", side_effect=rows),
              patch.object(barter, "log")):
            barter.run(ctx)
        self.assertEqual(menus.call_count, 2)

    def test_four_presses_keep_the_native_price_and_no_reopen(self):
        two = counter(self.host, Purse(2, 74), 2, 526)
        three = counter(Purse(3, 79), two.guest, 1, 537)
        four = counter(three.host, Purse(3, 61), 0, 550)
        self.run_sales([self.before, self.after, self.after, two, two, three, three, four])
        buyers = ("guest", "guest", "host", "guest")
        self.assertEqual(self.ctx.tap_key.call_args_list, [call(buyer, barter.ACTIVATE_KEY) for buyer in buyers])
        receipts = json.loads(self.evidence.read_text())
        self.assertEqual([r["paid"] for r in receipts], [13, 13, 11, 13])
        self.assertTrue(all(r["press_to_agreement_s"] >= r["after"]["seconds"] for r in receipts))
        self.assertEqual(receipts[-1]["after"]["reading"], asdict(four))

    def test_waits_for_the_correct_card_and_acknowledges_one_quantity_prompt(self):
        ctx = Mock()
        ctx.menu_var.side_effect = ["Old card", "Sweet Roll", 13, True]
        ctx.wait_for.side_effect = lambda label, observe, timeout: observe() or observe()
        receipt = {}
        with patch.object(barter, "monotonic", return_value=14):
            self.assertEqual(barter.buy_one(ctx, "guest", "Sweet Roll", receipt), (13, 14))
        self.assertTrue(receipt["quantity_prompt"])
        self.assertEqual(ctx.tap_key.call_args_list, [call("guest", barter.ACTIVATE_KEY), call("guest", 0x1C)])

    def test_bad_till_keeps_the_measurement_even_if_both_windows_stick(self):
        stale = replace(self.after, host_menu=self.before.host_menu)
        with self.assertRaisesRegex(Failure, "host till 500, expected 513"):
            self.run_sales([self.before, stale], stuck=True)
        receipt, = json.loads(self.evidence.read_text())
        self.assertEqual(receipt["before"]["reading"], asdict(self.before))
        self.assertEqual(receipt["after"]["reading"], asdict(stale))
        self.assertIn("host till 500, expected 513", receipt["after"]["differences"])
        self.assertEqual([str(e) for e in self.ctx.cleanup_errors], ["[host] barter closes", "[guest] barter closes"])
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("guest", barter.ACTIVATE_KEY),
                                                          call("host", barter.TAB_KEY), call("guest", barter.TAB_KEY)])

    def test_missing_readback_cannot_retry_or_pass(self):
        with self.assertRaisesRegex(Inconclusive, "missing count"):
            self.run_sales([self.before, Inconclusive("missing count")])
        self.ctx.tap_key.assert_called_once_with("guest", barter.ACTIVATE_KEY)
        self.assertNotIn("reading", json.loads(self.evidence.read_text())[0]["after"])

    def test_a_recording_error_does_not_erase_the_wrong_till_or_skip_cleanup(self):
        with (patch.object(barter, "atomic_write", side_effect=OSError("drive full")),
              self.assertRaisesRegex(Failure, "host till 500, expected 513")):
            self.run_sales([self.before, replace(self.after, host_menu=self.before.host_menu)], stuck=True)
        self.assertEqual(len(self.ctx.cleanup_errors), 3)
        self.assertIsInstance(self.ctx.cleanup_errors[0], OSError)
