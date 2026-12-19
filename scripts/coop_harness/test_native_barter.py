"""Both menus, actual holders, and both players have to agree after each purchase."""
import unittest
from dataclasses import replace
from unittest.mock import Mock, call, patch

from .actions import barter
from .checks import Missing
from .checks.barter import (
    Counter, Menu, Purse, Stock, carries, higher_speech, listed, named, price_problems, purchase, ready,
)
from .common import ACTIVATE_KEY, ENTER_KEY, IRON_SWORD, MENU_RIGHT_KEY, SWEETROLL, TAB_KEY
from .errors import GameCrash, Inconclusive, TestFailure as Failure
from .scenarios.items import native_barter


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
        self.assertTrue(price_problems(dict(host=[6], guest=[6, 6, 6]), "host"))
        self.assertFalse(price_problems(dict(host=[4], guest=[6, 6, 6]), "host"))
        self.assertTrue(price_problems(dict(host=[4], guest=[6, 6, 6]), "guest"))
        with self.assertRaises(Missing):
            price_problems(dict(host=[], guest=[6]), "host")

    def test_speech_must_be_higher_for_the_requested_customer(self):
        self.assertFalse(higher_speech(dict(host=100, guest=15), "host"))
        self.assertTrue(higher_speech(dict(host=15, guest=15), "host"))
        self.assertTrue(higher_speech(dict(host=100, guest=15), "guest"))

    def test_the_blade_is_a_stack_of_its_own(self):
        blade = dict(item=IRON_SWORD, name=barter.BLADE)
        self.assertFalse(carries([dict(item=1, name=""), blade], IRON_SWORD, barter.BLADE))
        for stacks in ([], [dict(blade, name="Iron Sword")], [dict(blade, item=1)]):
            self.assertTrue(carries(stacks, IRON_SWORD, barter.BLADE))

    def test_a_stale_entry_fails_and_an_unreadable_list_is_missing(self):
        self.assertFalse(listed(["Iron Dagger", barter.BLADE], barter.BLADE, 1))
        self.assertFalse(listed(["Iron Dagger"], barter.BLADE, 0))
        self.assertTrue(listed([barter.BLADE], barter.BLADE, 0))
        self.assertTrue(listed([], barter.BLADE, 1))
        for entries in (None, [None]):
            with self.subTest(entries=entries), self.assertRaises(Missing):
                listed(entries, barter.BLADE, 0)

    def test_an_item_needs_a_name(self):
        self.assertFalse(named(dict(name="Sweet Roll")))
        for reply in ({}, dict(name="")):
            with self.assertRaises(Missing):
                named(reply)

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

class Games:
    """Two menus in front of a till. A press moves one roll unless `stuck` loses it."""

    def __init__(self):
        self.keys, self.samples, self.calls = [], [], []
        self.menus = {"host": [], "guest": []}
        self.purses = {"host": Purse(0, 640), "guest": Purse(0, 640)}
        self.till, self.rolls, self.blade = 755, barter.ROLLS, True
        self.prices = {"host": 4, "guest": 6}
        self.prompt, self.refuse, self.stuck, self.stale_list = 0.0, set(), False, False
        self.panels = {"host": 1, "guest": 1}

    def ctx(self):
        ctx = Mock(failure=Failure, cleanup_errors=[])
        ctx.game.side_effect = lambda name: Mock(
            rpc=lambda request: self.rpc(name, request),
            read_status=lambda live=False: dict(menus=self.menus[name]))
        ctx.menus.side_effect = lambda name, required=False: set(self.menus[name])
        ctx.menu_var.side_effect = self.menu_var
        ctx.menu_entries.side_effect = lambda name, menu: [barter.BLADE] if self.blade or self.stale_list else []
        ctx.item_count.side_effect = self.item_count
        ctx.tap_key.side_effect = self.tap
        ctx.player_script_call.side_effect = lambda name, *_, **__: self.menus[name].append(barter.MENU)
        ctx.script_call.side_effect = self.take_blade
        ctx.observe.side_effect = lambda event, **data: self.samples.append(data)
        ctx.wait_for.side_effect = self.wait_for
        return ctx

    @staticmethod
    def wait_for(label, observe, timeout, *, explain=None):
        for _ in range(3):
            if result := observe():
                return result
        raise Failure(explain() if explain else label)

    def take_blade(self, *_, **__):
        self.blade = False

    def tap(self, name, key):
        self.keys.append((name, key))
        if key == ACTIVATE_KEY and not self.stuck:
            price, purse = self.prices[name], self.purses[name]
            self.purses[name] = Purse(purse.count + 1, purse.gold - price)
            self.till, self.rolls = self.till + price, self.rolls - 1
        elif key == MENU_RIGHT_KEY:
            self.panels[name] = 2
        elif key == barter.MENU_LEFT_KEY:
            self.panels[name] = 1
        elif key == TAB_KEY:
            self.menus[name].remove(barter.MENU)

    def menu_var(self, name, menu, path):
        fields = {"currentState": self.panels[name], "name": "Sweet Roll", "value": self.prices[name]}
        return fields[path.split(".")[-1]]

    def item_count(self, name, holder, item):
        if holder != 0x14:
            return int(self.blade)
        return self.purses[name].count if item == SWEETROLL else self.purses[name].gold

    def rpc(self, name, request):
        cmd = request["cmd"]
        if cmd in self.refuse:
            return dict(ok=False, error="menu stack busy")
        if cmd == "menu_flags":
            if barter.MENU not in self.menus[name]:
                return dict(ok=True, flags=None)
            return dict(ok=True, flags=0, player_gold=self.purses[name].gold, merchant_gold=self.till)
        if cmd == "guest_item_count":
            return dict(ok=True, count=self.item_count("guest", 0x14, request["item"]))
        if cmd == "item_count":
            return dict(ok=True, count=self.rolls, gold=5, chest=642, stored=0, stored_gold=self.till - 5)
        return dict(ok=True, value=self.prompt) if cmd == "menu_var" else dict(ok=True, name="Sweet Roll")


class BarterActions(unittest.TestCase):
    def setUp(self):
        self.games = Games()
        self.ctx = self.games.ctx()
        self.shop = barter.Shop(self.ctx, 73, barter.ROLLS)
        # The stocked shop is the only part Skyrim has to provide.
        patcher = patch.object(barter, "stock_shop", return_value=self.shop)
        patcher.start()
        self.addCleanup(patcher.stop)

    def open(self):
        self.shop.host.open_menu()
        self.shop.guest.open_menu()

    def receipts(self):
        return [s["row"] for s in self.games.samples if s.get("description", "").endswith("receipt")]

    def presses(self):
        return [name for name, key in self.games.keys if key == ACTIVATE_KEY]

    def test_four_purchases_press_once_each_and_never_reopen(self):
        native_barter.run(self.ctx)
        self.assertEqual(self.presses(), ["guest", "guest", "host", "guest"])
        self.assertEqual([r["paid"] for r in self.receipts()], [6, 6, 4, 6])
        self.assertTrue(all(r["price"] == r["paid"] and r["press_to_agreement_s"] >= 0 for r in self.receipts()))
        self.assertEqual(self.ctx.player_script_call.call_args_list,
                         [call("host", "Actor", "ShowBarterMenu", on=barter.VENDOR),
                          call("guest", "Actor", "ShowBarterMenu", on=73)])
        self.ctx.script_call.assert_called_once_with("host", "ObjectReference", "RemoveItem",
                                                     [{"form": IRON_SWORD}, 1, True, None], on=barter.VENDOR)
        self.assertEqual([c.args[3] for c in self.ctx.select_entry.call_args_list if "Categories" in c.args[2]],
                         ["Food", "Food", "Weapons"])
        self.assertEqual(self.games.menus, dict(host=[], guest=[]))
        self.assertFalse(self.ctx.cleanup_errors)

    def test_a_lost_purchase_fails_after_one_press_and_still_closes_both_menus(self):
        self.games.stuck = True
        with self.assertRaisesRegex(Failure, "guest rolls 0, expected 1") as caught:
            native_barter.run(self.ctx)
        self.assertNotIsInstance(caught.exception, Inconclusive)
        self.assertEqual(self.presses(), ["guest"])
        kept = next(s for s in self.games.samples if "after pressing Buy" in s["description"] and "row" in s)
        self.assertEqual(kept["row"].guest, Purse(0, 640))
        self.assertIn("guest paid 0, expected 6", kept["differences"])
        self.assertEqual(self.games.menus, dict(host=[], guest=[]))

    def test_a_shared_price_fails(self):
        self.games.prices["host"] = 6
        with self.assertRaisesRegex(Failure, "lower host price"):
            native_barter.run(self.ctx)

    def test_the_guests_stale_entry_fails_after_the_copy_lost_the_sword(self):
        self.games.stale_list = True
        with self.assertRaisesRegex(Failure, "Merchant's Blade entries.*1, expected 0"):
            native_barter.run(self.ctx)

    def test_a_closed_menu_fails_but_a_refused_reading_is_inconclusive(self):
        self.open()
        self.games.refuse = {"menu_flags"}
        with self.assertRaisesRegex(Inconclusive, "menu stack busy"):
            self.shop.snapshot()
        self.games.refuse = set()
        self.games.menus["host"].clear()
        with self.assertRaisesRegex(Failure, "host.*barter closed") as caught:
            self.shop.snapshot()
        self.assertNotIsInstance(caught.exception, Inconclusive)
        with self.assertRaisesRegex(Failure, "BarterMenu open False, expected True"):
            self.shop.expect_both_menus_open()
        self.assertFalse(self.presses())

    def test_unreadable_counts_are_inconclusive(self):
        self.open()
        self.ctx.item_count.side_effect = lambda *_: None
        with self.assertRaisesRegex(Inconclusive, "invalid counter reading"):
            self.shop.snapshot()

    def test_native_tills_are_read_apart_from_the_record_and_the_chest(self):
        self.open()
        row = self.shop.read(SWEETROLL)
        stock = Stock(Purse(4, 5), 642, Purse(0, 750))
        self.assertEqual(row, Counter(Purse(0, 640), Purse(0, 640), Purse(0, 640), stock, stock,
                                      Menu(640, 755), Menu(640, 755)))

    def test_a_gap_after_the_press_repeats_only_the_read(self):
        self.open()
        before = self.shop.snapshot()
        self.shop.guest.buy_one(SWEETROLL)
        with patch.object(self.shop, "read", side_effect=[Inconclusive("busy"), self.shop.read(SWEETROLL)]):
            self.shop.expect_purchase(before, buyer=self.shop.guest, item=SWEETROLL, price=6)
        self.assertEqual(self.presses(), ["guest"])

    def test_a_gap_at_the_deadline_is_inconclusive_and_keeps_the_last_reading(self):
        self.open()
        before = self.shop.snapshot()
        self.shop.guest.pressed = 0
        with (patch.object(self.shop, "read", side_effect=[before, *[Inconclusive("no reply")] * 2]),
              self.assertRaisesRegex(Inconclusive, "no reply")):
            self.shop.expect_purchase(before, buyer=self.shop.guest, item=SWEETROLL, price=6)
        self.assertEqual(self.games.samples[-1]["row"], before)
        self.assertTrue(self.games.samples[-1]["differences"])
        self.assertFalse(self.shop.guest.prices)

    def test_a_reply_after_the_deadline_cannot_pass(self):
        self.open()
        before = self.shop.snapshot()
        self.shop.guest.buy_one(SWEETROLL)
        with (patch("coop_harness.evidence.monotonic", side_effect=[10, 13, 13, 13]),
              self.assertRaisesRegex(Inconclusive, "after the deadline")):
            self.shop.expect_purchase(before, buyer=self.shop.guest, item=SWEETROLL, price=6)

    def test_waits_for_the_right_card_before_pressing(self):
        self.open()
        self.games.keys.clear()
        cards = iter(["Tomato", 6, "Sweet Roll", 6])
        self.ctx.menu_var.side_effect = lambda *_: next(cards)
        self.assertEqual(self.shop.guest.buy_one(SWEETROLL), 6)
        self.assertEqual(self.presses(), ["guest"])
        self.games.keys.clear()
        self.ctx.menu_var.side_effect = lambda *_: "Tomato"
        with self.assertRaises(Failure):
            self.shop.guest.buy_one(SWEETROLL)
        self.assertFalse(self.games.keys)

    def test_accepts_one_quantity_prompt(self):
        self.open()
        for prompt, keys in ((0.0, [ACTIVATE_KEY]), (100.0, [ACTIVATE_KEY, ENTER_KEY])):
            with self.subTest(prompt=prompt):
                self.games.prompt = prompt
                self.games.keys.clear()
                self.shop.guest.buy_one(SWEETROLL)
                self.assertEqual(self.games.keys, [("guest", key) for key in keys])
        # A wrong path reads null. It hid an open prompt until 2026-12-19, so it is no reading, like a refused one.
        for prompt, refuse in ((None, set()), (0.0, {"menu_var"})):
            self.games.prompt, self.games.refuse = prompt, refuse
            self.games.keys.clear()
            with self.assertRaises(Inconclusive):
                self.shop.guest.buy_one(SWEETROLL)
            self.assertEqual(self.games.keys, [("guest", ACTIVATE_KEY)])

    def test_a_crash_stays_a_crash_and_the_other_menu_still_closes(self):
        def crash(customer, item):
            raise GameCrash("guest crashed")

        with (patch.object(barter.Customer, "buy_one", crash), self.assertRaises(GameCrash)):
            native_barter.run(self.ctx)
        self.assertEqual(self.games.menus, dict(host=[], guest=[]))

    def test_one_stuck_menu_does_not_keep_the_other_open(self):
        tap = self.games.tap
        self.ctx.tap_key.side_effect = lambda name, key: None if (name, key) == ("host", TAB_KEY) else tap(name, key)
        native_barter.run(self.ctx)
        error, = self.ctx.cleanup_errors
        self.assertIn("BarterMenu open True, expected False", str(error))
        self.assertFalse(self.games.menus["guest"])


class ShopStock(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=Failure, wait_for=Games.wait_for, cleanup_errors=[])
        self.speech = dict(host=(100, 0), guest=(15, 0))
        self.ctx.skill.side_effect = lambda game, _: self.speech[game]
        self.ctx.item_stacks.return_value = [dict(item=IRON_SWORD, name=barter.BLADE, count=1)]

    def stock(self, counts, higher="host"):
        self.ctx.item_count.side_effect = counts
        with patch.object(barter.population, "fresh") as fresh, patch.object(barter, "guest_speaker", return_value=73):
            shop = barter.stock_shop(self.ctx, higher)
        fresh.assert_called_once_with(self.ctx, barter.STORE)
        return shop

    def test_adds_money_speech_rolls_and_the_named_sword_before_the_menus(self):
        shop = self.stock([2, 6, 1])
        self.assertEqual((shop.copy, shop.rolls), (73, 6))
        self.assertEqual(self.ctx.console_on.call_args_list, [
            call("host", "player.additem f 500"), call("guest", "player.additem f 500"),
            call("host", "player.setav speechcraft 100"), call("host", f"1A672.additem {SWEETROLL:X} 4")])
        self.ctx.player_command.assert_called_once_with(
            "host", dict(cmd="give_item", item=IRON_SWORD, name=barter.BLADE, holder=barter.VENDOR))

    def test_an_unstocked_shop_is_inconclusive(self):
        for counts in ([None], [2, 2, 2, 2], [2, 6, 2, 2, 2]):
            with self.subTest(counts=counts), self.assertRaises(Inconclusive):
                self.stock(counts)
        with self.assertRaisesRegex(Inconclusive, "guest Speech 15, host 100"):
            self.stock([2, 6, 1], "guest")

    def test_the_named_sword_is_read_on_the_hosts_belethor(self):
        # A living NPC's copy holds none of the host's stock (pair-2 10:15: the guest's copy had no sword at all).
        self.stock([2, 6, 1])
        self.ctx.item_stacks.assert_called_with("host", barter.VENDOR)
        self.ctx.item_stacks.return_value = []
        with self.assertRaisesRegex(Inconclusive, "no Merchant's Blade"):
            self.stock([2, 6, 1])


if __name__ == "__main__":
    unittest.main()
