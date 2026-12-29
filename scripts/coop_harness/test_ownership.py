"""What one player buys belongs to the party: the sale, the split price and the other player's use of it."""
import unittest
from unittest.mock import Mock, call, patch

from .actions import ownership as buying
from .checks import Missing, inventory, ownership
from .common import PLAYER_BASE, PLAYER_FACTION
from .errors import Inconclusive, TestFailure
from .offline import Failed, polls


def scenario():
    ctx = Mock(failure=Failed, cleanup_errors=[], wait_for=polls(1))
    ctx.player_golds.return_value = {"": 500, "client": 300}
    ctx.party_bounty.return_value = dict(host={}, guest={})
    return ctx


class Beds(unittest.TestCase):
    def test_escape_waits_for_the_sleep_menus_slider(self):
        # Pressed 40 ms after the menu opened, and it stayed open.
        log, hours = [], iter([None, 1.0])
        ctx = scenario()
        ctx.wait_for = polls(2)
        ctx.menus.side_effect = lambda game, **options: ["HUD Menu"] + ([] if "escape" in log else [buying.SLEEP_MENU])
        ctx.game.return_value.read_status.side_effect = lambda **options: dict(menus=ctx.menus("client"))
        ctx.tap_key.side_effect = lambda *args: log.append("escape")

        def slider(*args):
            log.append("slider")
            return next(hours)

        with patch.object(buying, "menu_hours", side_effect=slider), \
                patch.object(buying.dialogue, "input_state"), patch.object(buying, "input_problems", return_value=[]):
            buying.sleeps_in(ctx, "guest", 5)
        self.assertEqual(log, ["slider", "slider", "escape"])


class Sales(unittest.TestCase):
    def test_both_games_need_the_partys_owner_and_horse_faction(self):
        ours = dict(owner=PLAYER_FACTION, rank=1)
        self.assertFalse(ownership.partys_horse(dict(host=ours, guest=ours), PLAYER_FACTION))
        problems = ownership.partys_horse(dict(host=ours, guest=dict(owner=7, rank=0)), PLAYER_FACTION)
        self.assertEqual(len(problems), 2)
        self.assertTrue(all(problem.startswith("[guest]") for problem in problems))
        with self.assertRaises(Missing):
            ownership.partys_horse(dict(host=ours, guest=dict(owner=PLAYER_FACTION, rank=None)), PLAYER_FACTION)

    def test_the_name_must_be_real_and_the_same(self):
        self.assertFalse(ownership.horse_names(dict(host="Queen Alfsigr", guest="Queen Alfsigr")))
        self.assertTrue(ownership.horse_names(dict(host="Horse", guest="Horse")))
        self.assertTrue(ownership.horse_names(dict(host="Ana", guest="Ben")))
        with self.assertRaises(Missing):
            ownership.horse_names(dict(host=None, guest=None))

    def test_something_already_the_partys_is_not_for_sale(self):
        self.assertFalse(ownership.for_sale(0, PLAYER_BASE))
        self.assertTrue(ownership.for_sale(PLAYER_BASE, PLAYER_BASE))
        with self.assertRaises(Missing):
            ownership.for_sale(None, PLAYER_BASE)

    def test_the_seller_is_seated_and_offers_the_paid_line(self):
        self.assertFalse(ownership.rental_line(22, 20))
        self.assertTrue(ownership.rental_line(20, 20))
        self.assertTrue(ownership.rental_line(0, 20))
        self.assertFalse(ownership.seated(dict(furniture=10, has_3d=True)))
        self.assertEqual(len(ownership.seated(dict(furniture=0, has_3d=False))), 2)

    def test_the_price_is_split_once_and_rounded_down(self):
        ctx = scenario()
        room = buying.Room(ctx, 40, 5)
        room.expect_price_split()
        self.assertEqual(ctx.wait_golds.call_args.args[1], {"": 495, "client": 295})
        self.assertEqual(inventory.after_payment({"": 9, "client": 9}, 5), {"": 7, "client": 7})

    def test_the_bought_horse_is_the_one_that_changed_owner(self):
        ctx = scenario()
        rows = {1: dict(id=1, actor=True, owner=PLAYER_FACTION), 2: dict(id=2, actor=True, owner=7),
                3: dict(id=3, owner=7)}
        ctx.player_command.side_effect = lambda game, request: dict(references=list(rows.values()))
        ctx.host_npc_state.return_value = dict(session_id=9)
        ctx.copy_of.return_value = 22
        stables = buying.Stables(ctx)

        def sell(*_):
            rows[2] = dict(rows[2], owner=PLAYER_FACTION)
            rows[3] = dict(rows[3], owner=PLAYER_FACTION)

        ctx.pick_with_keys.side_effect = sell
        with patch.object(buying, "talk"), patch.object(buying.dialogue, "option"):
            stables.host_buys_horse()
        self.assertEqual((stables.horse, stables.copy), (2, 22))
        ctx.name_handle.assert_called_once_with("horse", {"host": 2, "guest": 22})


class Use(unittest.TestCase):
    def test_any_changed_or_unread_bounty_is_noticed(self):
        clean = dict(host={"A": [0, 10]}, guest={"A": [0, 10]})
        self.assertFalse(ownership.no_new_bounty(dict(before=clean, after=clean)))
        changed = dict(clean, guest={"A": [0, 10], "B": [5, 0]})
        self.assertEqual(len(ownership.no_new_bounty(dict(before=clean, after=changed))), 1)
        with self.assertRaises(Missing):
            ownership.no_new_bounty(dict(before=clean, after=dict(host=clean["host"])))

    def test_the_bed_must_be_the_partys_on_both_games(self):
        ctx = scenario()
        room = buying.Room(ctx, 40, 5)
        ctx.player_command.side_effect = lambda game, request: dict(owner=0 if game else PLAYER_BASE)
        with self.assertRaisesRegex(Failed, "guest") as failed:
            room.expect_partys_bed()
        self.assertEqual(failed.exception.verdict, "FAIL")

    def test_a_key_missing_from_the_hosts_record_fails(self):
        ctx = scenario()
        house = buying.House(ctx)
        ctx.item_count.return_value = 1
        ctx.player_command.return_value = dict(count=1)
        house.expect_key_for_everyone()
        ctx.player_command.return_value = dict(count=0)
        with self.assertRaisesRegex(Failed, "record"):
            house.expect_key_for_everyone()

    def test_a_decorating_upgrade_not_bought_yet_offers_no_chest_or_bed(self):
        cell = buying.BREEZEHOME_CELL
        rows = [dict(id=1, cell=cell, flags=0x800, base=10, items=[[0xF, 5]]),
                dict(id=2, cell=cell, flags=0, base=10, items=[[0xF, 5]]),
                dict(id=3, cell=cell, flags=0x800, base=11), dict(id=4, cell=cell, flags=0, base=11),
                dict(id=5, cell=cell + 1, flags=0, base=10, items=[[0xF, 5]]),
                dict(id=6, cell=cell, flags=0, base=10, items={})]
        names = {10: "Chest", 11: "Single Bed"}
        ctx = Mock()
        ctx.player_command.side_effect = lambda _, request: (
            dict(references=rows) if request["cmd"] == "world_state" else dict(name=names[request["form"]]))
        self.assertEqual(buying.furniture(ctx), dict(beds=[4], chests=[2, 6]))

    def test_taking_all_credits_the_hosts_bag_and_leaves_both_chests_empty(self):
        # A guest's closed chest shows nothing of the host's change until it opens.
        def visit(*, stocked=1, gained=1, guest=None, bag=4):
            ctx, taken = scenario(), []
            self.take_all = ctx.tap_key
            ctx.tap_key.side_effect = lambda *args: taken.append(args)
            ctx.item_count.side_effect = lambda game, holder, item: (
                (bag if bag is None else bag + gained * bool(taken)) if holder == 0x14 else stocked * bool(ctx.console_on.called))
            ctx.container_items.side_effect = lambda game, ref: (guest or {}) if game else {}
            with patch.object(buying, "furniture", return_value=dict(beds=[1], chests=[2])), \
                    patch.object(buying, "reachable_chest", return_value=2), patch.object(buying, "wait_menu"), \
                    patch.object(buying.dialogue, "input_state"), patch.object(buying, "input_problems", return_value=[]):
                buying.House(ctx).host_empties_container()
            return ctx

        self.assertNotIn("client", [call.args[0] for call in visit().item_count.call_args_list])
        for unread in (dict(stocked=0), dict(bag=None)):
            with self.subTest(unread), self.assertRaises(Inconclusive):
                visit(**unread)
            self.take_all.assert_not_called()
        for label, wrong in dict(not_credited=dict(gained=0), guest_keeps_it=dict(guest={0x64B3D: 1})).items():
            with self.subTest(label), self.assertRaises(Failed) as failed:
                visit(**wrong)
            self.assertEqual(failed.exception.verdict, "FAIL")

    def test_a_new_laboratorys_satchel_must_hold_the_same_for_both(self):
        ctx = scenario()
        house = buying.House(ctx)
        held = {"": {1: 1}, "client": {1: 1}}
        ctx.container_items.side_effect = lambda game, ref: held[game]
        house.expect_new_furniture_filled()
        ctx.console_on.assert_called_once_with("host", "E4EC8.enable")
        for empty in ({"client": {}}, {"": {}, "client": {}}):
            held.update(empty)
            with self.subTest(empty), self.assertRaises(Failed):
                house.expect_new_furniture_filled()

    def test_only_a_blocked_placement_allows_selecting_another_chest(self):
        ctx = scenario()
        ctx.place_before.side_effect = [Inconclusive("no clear spot"), None]
        self.assertEqual(buying.reachable_chest(ctx, "", [42, 32]), 42)
        ctx.place_before.side_effect = Inconclusive("game crashed")
        with self.assertRaisesRegex(Inconclusive, "crashed"):
            buying.reachable_chest(ctx, "", [42, 32])
        ctx.place_before.side_effect = Inconclusive("no clear spot")
        with self.assertRaisesRegex(Inconclusive, "no spot"):
            buying.reachable_chest(ctx, "", [42, 32])


class Restoration(unittest.TestCase):
    def test_a_failed_horse_sale_still_goes_home_and_returns_the_gold(self):
        ctx = scenario()
        ctx.player_command.return_value = dict(references=[])
        with patch.object(buying, "world"), patch.object(buying, "body", return_value=dict(riding=False)):
            with self.assertRaisesRegex(TestFailure, "no sale"), buying.whiterun_stables(ctx):
                raise TestFailure("no sale")
        ctx.get_off.assert_not_called()
        ctx.release_host_npc.assert_not_called()
        ctx.set_golds.assert_called_once_with({"": 500, "client": 300}, wait=False)
        self.assertEqual(ctx.cleanup_errors, [])

    def test_a_bought_horse_returns_to_its_owner(self):
        ctx = scenario()
        ctx.player_command.side_effect = lambda game, request: dict(references=[dict(id=2, actor=True, owner=7)])
        with patch.object(buying, "world"), patch.object(buying, "body", return_value=dict(riding=True)):
            with buying.whiterun_stables(ctx) as stables:
                stables.horse = 2
        ctx.get_off.assert_called_once_with("client")
        ctx.crime_command.assert_called_once_with("", "set_owner", target=2, owner=7)
        ctx.release_host_npc.assert_called_once_with(2)

    def test_a_failed_rental_removes_hulda_and_restores_the_bed(self):
        ctx = scenario()
        ctx.spawn_host_npc.return_value = (40, 1, 41)
        ctx.script_var.return_value = 5
        ctx.player_command.side_effect = lambda game, request: dict(owner=8)
        with self.assertRaisesRegex(TestFailure, "refused"), buying.room_to_rent(ctx):
            raise TestFailure("refused")
        ctx.crime_command.assert_called_once_with("", "set_owner", target=5, owner=8)
        self.assertIn(call("", "00000028.markfordelete"), ctx.console_on.call_args_list)


if __name__ == "__main__":
    unittest.main()
