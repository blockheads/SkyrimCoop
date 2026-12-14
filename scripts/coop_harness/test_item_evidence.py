"""Native observations and one-shot actions in the inventory and ownership stories."""
import json
import unittest
from unittest.mock import Mock, call, patch

from .actions.inventory import InventoryActions
from .checks import Missing, chest, inventory, items, ownership
from .common import ACTIVATE_KEY, DOWN_KEY, HEIRLOOM, HOME_CELL, ITEM_LISTS, MENU_RIGHT_KEY, SMALL_CHEST, TAB_KEY, TAKE_ALL_KEY
from .errors import Inconclusive, TestFailure as Failure
from .reporting import Reporting
from .scenarios import chest as native, inventory as bags, objects, ownership as property_use, party_items as party
from .test_live_oracles import wait


def gold(host, guest):
    return {"host player": host, "client copy": host, "client player": guest, "host copy": guest}


def scenario():
    return Mock(failure=Failure, wait_for=wait, cleanup_errors=[])


class ChestEvidence(unittest.TestCase):
    def test_the_guest_refreshes_on_open_and_bag_borrowing_only_matters_after_close(self):
        rows = dict(host=dict(held=2, carried=5, expected=5), guest=dict(held=0, carried=3, expected=3))
        carried = dict(host=5, guest=3)
        self.assertEqual(chest.contents(rows, 2, carried), [])
        self.assertIn("guest chest", " ".join(chest.contents(rows, 2, carried, check_guest=True)))
        rows["guest"].update(held=2, carried=None)
        self.assertEqual(chest.contents(rows, 2, check_guest=True), [])
        with self.assertRaisesRegex(Missing, "guest carried"):
            chest.contents(rows, 2, carried)
        with self.assertRaises(Missing):
            chest.settled(dict(expected=0, carried=False))
        self.assertEqual(chest.settled(dict(expected=0, carried=0)), [])

    def test_one_poll_includes_both_games_even_when_the_host_chest_is_wrong(self):
        ctx = scenario()
        host = dict(held=0, carried=3, expected=4)
        guest = dict(held=1, carried=5, expected=6)
        ctx.player_command.side_effect = [host, guest] * 3
        with self.assertRaisesRegex(Failure, "guest expected") as error:
            native.observe(ctx, "refill", 2, dict(host=0, guest=0), check_guest=True)
        self.assertNotIsInstance(error.exception, Inconclusive)
        self.assertEqual(ctx.player_command.call_count, 6)
        evidence = ctx.observe.call_args.kwargs
        self.assertEqual(evidence["row"], dict(host=host, guest=guest))
        self.assertEqual(len(evidence["differences"]), 6)

    def test_taking_requires_the_item_on_the_open_list_and_the_other_menu_closed(self):
        ctx = scenario()
        ctx.menu_var.side_effect = [1.0, "Gem"] * 3
        with self.assertRaisesRegex(Failure, "Sweet Roll listed"):
            native.visible_roll(ctx, "guest", "entry")
        ctx.menu_var.side_effect = [1.0, None] * 3
        with self.assertRaises(Inconclusive):
            native.visible_roll(ctx, "guest", "entry")
        ctx.game.return_value.read_status.return_value = {"menus": ["ContainerMenu"]}
        ctx.menu_var.side_effect = [2.0, 1.0, "Sweet Roll"]
        ctx.menus.return_value = set()
        with self.assertRaisesRegex(Failure, "ContainerMenu open"):
            native.take(ctx, "host", 2, dict(host=0, guest=0))
        ctx.take_from_open_container.assert_not_called()

    def test_take_all_presses_r_once_after_the_state_changes(self):
        ctx = scenario()
        ctx.menu_var.side_effect = [None, 0, 1.0]
        ctx.takes_input.side_effect = [False, True]
        InventoryActions.take_from_open_container(ctx, "guest")
        ctx.tap_key.assert_called_once_with("guest", TAKE_ALL_KEY)
        self.assertEqual(ctx.menu_var.call_count, 3)
        self.assertEqual(ctx.takes_input.call_count, 2)

    def test_live_edit_then_stale_closed_refill_reopen_and_host_take(self):
        def bag(held, count):
            return dict(held=held, carried=count, expected=count)

        ctx = scenario()
        ctx.game.return_value.read_status.return_value = dict(menus=[])
        ctx.takes_input.return_value = True
        ctx.take_from_open_container.side_effect = lambda who: InventoryActions.take_from_open_container(ctx, who)
        ctx.menus.side_effect = [set(), {"ContainerMenu"}, set()]
        ctx.menu_var.side_effect = [2, 1, "Sweet Roll", 2, 1, "Sweet Roll", 2, 1, "Sweet Roll", 2]
        ctx.player_command.side_effect = [
            bag(0, 4), bag(0, 1), bag(0, 4), bag(0, 1), bag(3, 4), bag(3, None),
            bag(0, 4), bag(0, 4), bag(2, 4), bag(0, 4), bag(2, 4), bag(2, None), bag(0, 6), bag(0, 4)]
        with patch.object(native.pickup, "connect"):
            native.run(ctx)
        self.assertFalse(ctx.cleanup_errors)
        self.assertEqual(ctx.activate_on.call_args_list, [call(who, SMALL_CHEST) for who in ("guest", "guest", "host")])
        self.assertEqual(ctx.tap_key.call_args_list, [call("guest", TAKE_ALL_KEY), call("guest", TAB_KEY), call("host", TAKE_ALL_KEY)])
        self.assertEqual(ctx.player_command.call_count, 14)

    def test_every_item_difference_survives_json_round_trip(self):
        row = dict(host={8: 1, 9: 2}, guest={7: 1, 9: 1})
        self.assertEqual(len(chest.agreement(row)), 3)
        self.assertEqual(chest.agreement(row), chest.agreement(json.loads(json.dumps(row))))
        self.assertEqual(chest.agreement(dict(host={}, guest={})), [])
        with self.assertRaises(Missing):
            chest.agreement(dict(host={}, guest=None))
        with self.assertRaises(Missing):
            chest.agreement(dict(host={"bad": 1}, guest={}))


class InventoryEvidence(unittest.TestCase):
    def test_income_and_personal_spends_require_the_right_opposite_copies(self):
        self.assertEqual(inventory.balances(gold(20, 30), {"": 20, "client": 30}), [])
        row = gold(30, 20)
        row.update({"client copy": 20, "host copy": 30})
        self.assertEqual(len(inventory.balances(row, {"": 20, "client": 30})), 4)
        del row["host copy"]
        with self.assertRaisesRegex(Missing, "host copy"):
            inventory.balances(row)
        before = ["earlier", "Ana spent 30 gold"]
        self.assertTrue(inventory.spend_chat(before, before, "Ana"))
        self.assertTrue(inventory.spend_chat(["Ben spent 30 gold"], before, "Ana"))
        self.assertFalse(inventory.spend_chat(["Ana spent 30 gold", "Ana spent 30 gold"], before, "Ana"))

    def test_equipment_equality_does_not_hide_a_lost_helmet_or_an_unread_actor(self):
        self.assertEqual(inventory.same_equipment(dict(owner=[7, 9], copy=[9, 7]), 7), [])
        self.assertTrue(inventory.same_equipment(dict(owner=[9], copy=[9]), 7))
        self.assertTrue(inventory.same_equipment(dict(owner=[7], copy=[7, 9]), 7))
        with self.assertRaises(Missing):
            inventory.same_equipment(dict(owner=[7]), 7)

    def test_guest_draw_and_sheathe_keep_the_same_copy_and_require_an_observed_removal(self):
        sword = [bags.IRON_SWORD]
        for outcome in ("removed", "missing", "replaced"):
            ctx = scenario()
            ctx.other_player.side_effect = lambda actors: int(next(iter(actors)))
            ctx.actor_state.side_effect = [dict(equipment=sword), *([{}] * 3 if outcome == "missing" else [dict(equipment=[])])]
            final = "82" if outcome == "replaced" else "81"
            ctx.actors_on.side_effect = [{"81": dict(equipped=sword)}, {"81": dict(weapon_drawn=True)},
                                         {"81": dict(weapon_drawn=False)}, {final: dict(equipped=[])}]
            with self.subTest(outcome=outcome):
                if outcome == "removed":
                    bags.scenario_player_equipment_guest(ctx)
                elif outcome == "missing":
                    with self.assertRaises(Inconclusive):
                        bags.scenario_player_equipment_guest(ctx)
                else:
                    with self.assertRaisesRegex(Failure, "copy 82, expected 81"):
                        bags.scenario_player_equipment_guest(ctx)
            ctx.give_sword.assert_called_once_with("client")
            ctx.draw.assert_called_once_with("client")
            ctx.sheathe.assert_called_once_with("client")
            ctx.console_on.assert_called_once_with("client", f"player.unequipitem {bags.IRON_SWORD:08X}")

    def test_npc_changes_equipment_without_the_player_ready_weapon_input(self):
        ctx = scenario()
        ctx.spawn_host_npc.return_value = (40, 1, 41)
        ctx.actors_on.side_effect = [{"41": dict(equipped=[bags.IRON_SWORD])}, {"41": dict(equipped=[])}]
        ctx.actor_state.side_effect = [dict(equipment=[bags.IRON_SWORD]), dict(equipment=[]),
                                       dict(equipment=[bags.HELMET]), dict(equipment=[8, bags.HELMET]), dict(equipment=[bags.HELMET, 8])]
        bags.scenario_npc_equipment_lifecycle(ctx)
        ctx.draw.assert_not_called()
        self.assertEqual([c.args[1] for c in ctx.console_on.call_args_list],
                         ["00000028.additem 00012EB7 1", "00000028.equipitem 00012EB7", "00000028.unequipitem 00012EB7",
                          "28.additem 12E4D 1", "28.equipitem 12E4D"])

    def test_outfit_removed_but_the_hosts_worn_count_also_changed(self):
        for after in (2, 1, None):
            ctx = scenario()
            ctx.player_command.side_effect = [dict(worn=2), dict(worn=3), {}, dict(worn=0), dict(worn=after)]
            with self.subTest(after=after), patch.object(native.pickup, "connect"):
                if after == 2:
                    bags.scenario_native_unequip(ctx)
                else:
                    with self.assertRaises(Inconclusive if after is None else Failure):
                        bags.scenario_native_unequip(ctx)
            self.assertEqual(ctx.player_command.call_args_list.count(call("guest", {"cmd": "unequip_all"})), 1)

    def test_copy_must_keep_hide_through_more_than_300_frames_without_an_iron_relapse(self):
        def frame(n, form="42", *armor):
            return dict(frames=dict(frames=n), world={form: dict(player=True, equipment=list(armor or [bags.HIDE_ARMOR]))})

        ctx = scenario()
        status = ctx.game.return_value.read_status
        status.side_effect = [frame(5), frame(305), frame(306)]
        bags.keeps_hide(ctx)
        self.assertEqual(status.call_count, 3)
        for changed in (frame(6, "52"), frame(6, "42", bags.IRON_ARMOR, bags.HIDE_ARMOR), {"world": {"20": {}}}):
            status.side_effect = [frame(5), changed, frame(306)]
            with self.assertRaisesRegex(Failure, "guest copy|still equipped"):
                bags.keeps_hide(ctx)

    def test_renamed_tempered_enchanted_stack_is_compared_field_by_field(self):
        self.assertEqual(inventory.dropped([dict(HEIRLOOM, health=1.409, charge=799.1)], HEIRLOOM), [])
        bad = dict(HEIRLOOM, name="", health=1, enchantment=0, enchant_charge=0, charge=799)
        self.assertEqual(len(inventory.dropped([bad], HEIRLOOM)), 5)
        self.assertTrue(inventory.dropped([], HEIRLOOM))
        with self.assertRaises(Missing):
            inventory.heirloom(dict(HEIRLOOM, health=None), HEIRLOOM)
        ctx = scenario()
        ctx.loose_swords.return_value = {8: {}, 9: {}, 10: {}}
        with self.assertRaisesRegex(Failure, "2 new"):
            InventoryActions.new_loose_sword(ctx, "", {8})

    def test_both_droppers_preserve_the_asymmetric_twin_and_pickup_checks(self):
        for dropper, action in (("", bags.scenario_host_drop_reaches_guest), ("client", bags.scenario_guest_drop_reaches_host)):
            receiver = party.other(dropper)
            ctx = scenario()
            original = ({"": set(), "client": set()}, {"": 0, "client": 0}, {"": 0, "client": 0})
            ctx.heirloom_start.return_value = original
            ctx.heirlooms.side_effect = [1, 1, 0] if dropper else [1, 1, 0, 1]
            ctx.player_command.side_effect = [{}, dict(object=51), {}]
            ctx.item_stacks.return_value = [HEIRLOOM]
            ctx.new_loose_sword.return_value = 52
            ctx.loose_swords.side_effect = [{51: {}} if dropper else {}, {}]
            ctx.item_count.return_value = 1
            with self.subTest(dropper=dropper), patch.object(bags, "stays_where_it_rests") as watch:
                action(ctx)
            watch.assert_called_once_with(ctx, dropper, 51, receiver, 52)
            self.assertEqual(ctx.player_command.call_args_list, [
                call(dropper, dict(cmd="give_item", **HEIRLOOM)), call(dropper, dict(cmd="drop", item=bags.IRON_SWORD)),
                call(receiver, dict(cmd="activate", object=52))])
            self.assertEqual(ctx.item_stacks.call_args_list, ([] if dropper else [call("", 51)]) + [call(receiver, 52)])
            self.assertEqual(ctx.settled.call_count, int(bool(dropper)))
            ctx.put_back_heirlooms.assert_called_once_with(*original)

    def test_a_single_fall_cannot_be_erased_by_a_snap_back(self):
        ctx = scenario()
        body = dict(awake=False, position=[0, 0, 30])
        ctx.body_of.side_effect = [body, body, dict(position=[0, 0, 24]), body]
        with (patch.object(bags.time, "monotonic", side_effect=[0, 1, 2, 10]), patch.object(bags.time, "sleep"),
              self.assertRaisesRegex(Failure, "fell 6.0")):
            bags.stays_where_it_rests(ctx, "", 4, "client", 8)
        self.assertEqual(ctx.body_of.call_args_list.count(call("", 4)), 1)
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["farthest"], [0, 0, 24])
        self.assertEqual(inventory.drift(dict(rest=[0, 0, 30], lowest=[0, 0, 25], farthest=[0, 0, 25], at=1)), [])
        with self.assertRaises(Missing):
            inventory.resting(dict(awake=False))

    def test_door_lock_round_trip_requires_level_and_the_original_saved_bytes(self):
        ctx = scenario()
        ctx.other_players.return_value = {12: []}
        ctx.inner_door.return_value = 42
        locked = dict(has_lock=True, locked=True, lock_level=50)
        ctx.cell_objects.side_effect = [{42: locked}, {42: dict(locked, locked=False)}, {42: locked}]
        ctx.form_save.side_effect = [dict(flags=1), dict(data="aa"), dict(data="aa"), dict(data="abc0"), dict(data="abc1")]
        ctx.door_lock.return_value = (True, 50)
        with self.assertRaisesRegex(Failure, "abc1"):
            bags.scenario_form_state_round_trips(ctx)
        self.assertEqual(ctx.player_command.call_args.args[1]["data"], "abc0")
        self.assertEqual(ctx.lock_on.call_args_list[-2:], [call("", 42, False), call("client", 42, False)])
        self.assertTrue(inventory.lock(dict(locked, lock_level=49), True))
        with self.assertRaises(Missing):
            inventory.saved_lock("")


class PartyEvidence(unittest.TestCase):
    def test_every_player_and_copy_read_once_and_a_tagged_plain_key_fails_immediately(self):
        ctx = scenario()
        ctx.player_copy.return_value = 51
        ctx.item_stacks.return_value = []
        ctx.item_count.return_value = 1
        party.keys_are(ctx, items.everyone(1), "all keys returned")
        self.assertEqual(ctx.player_copy.call_count, 2)
        self.assertEqual(ctx.item_count.call_count, 4)
        self.assertEqual(ctx.item_stacks.call_count, 4)
        ctx.item_stacks.side_effect = [[dict(item=party.KEY, name=party.TAGGED, count=1)], [], [], []]
        with self.assertRaisesRegex(Failure, "tagged"):
            party.keys_are(ctx, items.everyone(1), "another find")
        self.assertEqual(ctx.item_stacks.call_count, 8)

    def test_copying_storing_and_taking_are_symmetric(self):
        self.assertEqual(items.keepers("", 0), gold(1, 0))
        self.assertEqual(items.keepers("client", 0), gold(0, 1))
        for finder in ("", "client"):
            keeper = party.other(finder)
            ctx = scenario()
            ctx.container_items.return_value = {}
            ctx.world_state.return_value = {}
            ctx.player_copy.return_value = 51
            ctx.item_stacks.return_value = []
            expected = [items.everyone(0), items.everyone(1), items.keepers(finder, 0), items.everyone(1),
                        items.everyone(1), items.keepers(finder, 0)]
            ctx.item_count.side_effect = [row[who] for row in expected for who in items.HOLDERS] + [1, 1] + [1] * 6 + [0]
            ctx.system_chat.return_value = ["Key to Breezehome for the party"]
            with patch.object(party, "loose_keys", side_effect=[[], [], [42]]):
                party.scenario_party_item_moves(ctx, finder)
            self.assertEqual(ctx.player_command.call_args_list, [
                call(finder, {"cmd": "give_item", "item": party.KEY}),
                call(keeper, {"cmd": "drop", "item": party.KEY, "plain": True}),
                call(keeper, {"cmd": "activate", "object": 42}),
                call(keeper, {"cmd": "store", "item": party.KEY, "plain": True, "container": SMALL_CHEST})])
            ctx.take_all.assert_called_once_with(keeper, SMALL_CHEST)
            self.assertFalse(ctx.cleanup_errors)

    def test_no_missing_copy_can_fulfil_a_zero_count_or_receive_a_reward(self):
        ctx = scenario()
        ctx.player_copy.return_value = None
        ctx.item_count.return_value = 0
        with self.assertRaisesRegex(Inconclusive, "host copy"):
            party.everyone_has(ctx, party.CLAW, None, 0, "claw")
        before, after = gold(2, 4), gold(3, 5)
        self.assertFalse(items.reward(after, before))
        self.assertEqual(len(items.reward(before, before)), 4)
        after.pop("client copy")
        with self.assertRaisesRegex(Missing, "client copy"):
            items.reward(after, before)
        with self.assertRaisesRegex(Missing, "client copy"):
            items.reward(gold(3, 5), after)
        stacks = {who: [] for who in items.HOLDERS}
        self.assertFalse(items.plain_reward(stacks))
        stacks["host copy"] = [dict(name="[Q] Skooma", count=1)]
        self.assertTrue(items.plain_reward(stacks))

    def test_alias_reference_and_quest_global_must_match_the_action(self):
        self.assertFalse(inventory.alias_holds({"ref": 123}, 123))
        self.assertTrue(inventory.alias_holds({"ref": 124}, 123))
        self.assertEqual(items.quest_count({"global": 0.0}, 0), [])
        self.assertTrue(items.quest_count({"global": 0.0, "copy": 1}, 1))
        with self.assertRaises(Missing):
            items.quest_count({"global": False}, 0)
        aliases = {"1": [[42, "Bystander"]], "2": [[42, "Item"]]}
        self.assertEqual(items.drop_quest(aliases, 42), 2)
        self.assertTrue(items.holds_drop(aliases, 43))

    def test_drop_pickup_and_hand_back_reject_a_party_copy(self):
        for granted in (0, 1):
            for taken in (True, False):
                ctx = scenario()
                ctx.player_copy.return_value = 99
                ctx.item_count.side_effect = [1, 1, granted, 1] if taken else [1, 1, granted]
                action = party.scenario_dropped_item_guest_takes if taken else party.scenario_dropped_item_handed_back
                with (self.subTest(taken=taken, granted=granted), patch.object(party, "drop_quest_cleanup"),
                      patch.object(party, "quest_takes_drop", return_value=party.DROP_QUESTS[0])):
                    if granted:
                        with self.assertRaisesRegex(Failure, "expected 0"):
                            action(ctx)
                    else:
                        action(ctx)
                if taken:
                    ctx.use.assert_called_once_with("client", "dagger")

    def test_category_and_card_match_the_right_trader_and_positive_price(self):
        names = ["Belethor", "WEAPONS", "Ana", "WEAPONS"]
        self.assertEqual(items.category_index(names, ("Ana", "WEAPONS")), 3)
        self.assertTrue(items.category_shown(names[:-1], ("Ana", "WEAPONS")))
        self.assertFalse(items.card(dict(card=party.SWORD_TAGGED, price=32.0), party.SWORD_TAGGED))
        self.assertEqual(len(items.card(dict(card="Iron Sword", price=0), party.SWORD_TAGGED)), 2)
        with self.assertRaises(Missing):
            items.card(dict(card="Iron Sword", price=True), party.SWORD_TAGGED)
        self.assertTrue(items.sale(gold(50, 50), 50))
        self.assertFalse(items.sale(gold(51, 51), 50))
        self.assertTrue(items.merchant_empty([dict(name="", count=1)]))
        self.assertFalse(items.merchant_empty([]))

    def test_sale_and_buyback_follow_the_seller_buyer_and_same_merchant_in_all_three_variants(self):
        for action, seller, buyer in ((party.scenario_party_item_sold_host, "", "client"),
                                      (party.scenario_party_item_sold_guest, "client", ""),
                                      (party.scenario_party_item_bought_back_guest, "client", "client")):
            ctx = scenario()
            ctx.spawn_host_npc.return_value = (40, 1, 41)
            ctx.player_copy.return_value = 99
            ctx.carried_gold.side_effect = [gold(10, 11), gold(5000, 5000), gold(5001, 5001)]
            ctx.player_command.return_value = dict(name="Ana")
            ctx.menus.return_value = set()
            sword = [dict(item=party.SWORD, name=party.SWORD_TAGGED, count=1)]
            ctx.item_stacks.side_effect = ([[]] * 4 + [sword] * 4) * 2 + [[], sword, sword]
            with self.subTest(action=action.__name__), patch.object(party, "barter_trade") as trade:
                action(ctx)
            self.assertFalse(ctx.cleanup_errors)
            self.assertEqual(trade.call_args_list, [
                call(ctx, seller, 41 if seller else 40, ("Ana", "WEAPONS"), party.SWORD_TAGGED),
                call(ctx, buyer, 41 if buyer else 40, ("Belethor", "WEAPONS"), party.SWORD_TAGGED)])
            ctx.remove_host_npc.assert_called_once_with(40)
            ctx.set_golds.assert_called_once_with({"": 10, "client": 11})
            self.assertEqual(ctx.item_stacks.call_count, 19)

    def test_preexisting_quest_items_block_setup_without_deleting_the_players_stack(self):
        ctx = scenario()
        ctx.player_copy.return_value = 99
        ctx.item_stacks.return_value = [dict(item=party.KEY, name=party.TAGGED, count=1)]
        ctx.container_items.return_value = {}
        ctx.world_state.return_value = {}
        with self.assertRaisesRegex(Inconclusive, "tagged"):
            party.scenario_party_item_moves_guest(ctx)
        ctx.item_stacks.return_value = [dict(item=party.SWORD, name=party.SWORD_TAGGED, count=1)]
        ctx.spawn_host_npc.return_value = (40, 1, 41)
        ctx.carried_gold.return_value = gold(20, 20)
        with self.assertRaisesRegex(Inconclusive, "nobody starts"):
            party.scenario_party_item_sold_host(ctx)
        ctx.remove_host_npc.assert_called_once_with(40)
        ctx.player_command.assert_not_called()
        ctx.console_on.assert_not_called()

    def test_trade_uses_one_advance_per_highlight_and_one_confirmation_only_when_shown(self):
        for prompt in (True, False):
            ctx = scenario()
            ctx.game.return_value.read_status.return_value = dict(menus=["BarterMenu"])
            ctx.hud_messages.return_value = []
            ctx.carried_gold.return_value = gold(5000, 5000)

            def menu(game, label, path):
                if path.endswith(".currentState"):
                    return 2.0 if call(game, MENU_RIGHT_KEY) in ctx.tap_key.call_args_list else 1.0
                if path.endswith(".CategoriesList.selectedIndex"):
                    return ctx.tap_key.call_args_list.count(call(game, DOWN_KEY))
                if path.endswith("QuantityMenu_mc._visible"):
                    return prompt
                return {ITEM_LISTS + ".CategoriesList.entryList.length": 2.0,
                        ITEM_LISTS + ".CategoriesList.entryList.0.text": "Ana",
                        ITEM_LISTS + ".CategoriesList.entryList.1.text": "WEAPONS",
                        "_root.Menu_mc.ItemCard_mc.itemInfo.name": party.SWORD_TAGGED,
                        "_root.Menu_mc.ItemCard_mc.itemInfo.value": 20.0}.get(path)

            ctx.menu_var.side_effect = menu
            party.barter_trade(ctx, "client", 66, ("Ana", "WEAPONS"), party.SWORD_TAGGED)
            keys = [DOWN_KEY, MENU_RIGHT_KEY, ACTIVATE_KEY] + ([0x1C] if prompt else [])
            self.assertEqual(ctx.tap_key.call_args_list, [call("client", key) for key in keys])
            ctx.player_script_call.assert_called_once_with("client", "Actor", "ShowBarterMenu", on=66)


class OwnershipEvidence(unittest.TestCase):
    def test_sword_and_box_must_swap_both_ways(self):
        row = dict(sword=True, box=False)
        self.assertFalse(ownership.stone(row, True))
        self.assertEqual(len(ownership.stone(row, False)), 2)
        with self.assertRaises(Missing):
            ownership.stone(dict(sword=True), True)

    def test_sword_hands_must_match_the_original_slots_even_if_both_changed(self):
        row = dict(form=42, owner=[0, 7], copy=[0, 7])
        self.assertFalse(ownership.sword_hands(row, 42, 8))
        self.assertTrue(ownership.sword_hands(row, 42, 7))
        self.assertTrue(ownership.sword_hands(row, 42, 8, [7, 0]))
        self.assertTrue(ownership.sword_hands(dict(row, copy=[7, 0]), 42, 8))
        self.assertTrue(ownership.sword_hands(row, 43, 8))
        for hands in (None, [0], [False, 7]):
            with self.assertRaises(Missing):
                ownership.sword_hands(dict(row, copy=hands), 42, 8)
        with self.assertRaisesRegex(Missing, "equip"):
            ownership.stayed_unequipped([dict(kind="equip", actor=42)], 42, 8)

    def test_sword_box_uses_the_host_record_and_catches_a_transient_equip_on_either_activation(self):
        copy, staff = 0xFF000042, objects.HALLDIR_STAFF
        actor = dict(player=True, state=dict(hands=[0, 7]))
        for case in ("clean", "no staff", "truncated", "insertion", "return"):
            ctx = scenario()
            ctx.client_on_host.return_value = copy
            ctx.worlds.return_value = ({"20": {}, str(copy): actor}, {"20": actor})
            inserted = lambda: ctx.activate_on.call_count == 1
            ctx.door_state.side_effect = lambda game, ref: objects.DOOR_OPEN if inserted() else objects.DOOR_CLOSED
            ctx.ref_enabled.side_effect = lambda game, ref: (ref == objects.SWORD_IN_STONE) == inserted()
            ctx.game.return_value.rpc.side_effect = lambda request: dict(ok=True, count=int(not inserted()))

            def held(game, holder, item):
                if item == objects.RED_EAGLE_SWORD:
                    self.assertEqual(holder, 0x14)
                    return int(game == "client" and ctx.console_on.called and not inserted())
                ref = "player" if game else f"{holder:X}"
                added = call(game, f"{ref}.additem {staff:X} 1") in ctx.console_on.call_args_list
                return int(added and (game == "client" or case != "no staff"))

            def events(game, request):
                self.assertEqual(game, "")
                if not ctx.activate_on.called:
                    return dict(events=[], next=10, truncated=True)
                seq = 10 if inserted() else 13
                self.assertEqual(request, dict(cmd="engine_events", since=seq))
                equip = copy if case == ("insertion" if inserted() else "return") else 0x14
                return dict(next=seq + 3, truncated=case == "truncated", events=[
                    dict(seq=seq, kind="equip", actor=copy, item=7),
                    dict(seq=seq + 1, kind="equip", actor=equip, item=staff),
                    dict(seq=seq + 2, kind="unequip", actor=copy, item=staff)])

            ctx.item_count.side_effect = held
            ctx.player_command.side_effect = events
            ctx.engine_events = Reporting.engine_events.__get__(ctx)
            with self.subTest(case=case):
                if case == "no staff":
                    with self.assertRaisesRegex(Inconclusive, "carries the staff"):
                        objects.scenario_sword_box_asks_client(ctx)
                    ctx.activate_on.assert_not_called()
                elif case == "truncated":
                    with self.assertRaisesRegex(Inconclusive, "truncated=True"):
                        objects.scenario_sword_box_asks_client(ctx)
                elif case == "clean":
                    objects.scenario_sword_box_asks_client(ctx)
                    self.assertEqual(ctx.activate_on.call_args_list, [call("client", objects.SWORD_BOX),
                                                                     call("client", objects.SWORD_IN_STONE)])
                    record = dict(cmd="guest_item_count", item=objects.RED_EAGLE_SWORD)
                    self.assertEqual(ctx.game.return_value.rpc.call_args_list, [call(record)] * 3)
                    self.assertEqual(ctx.worlds.call_args_list, [call(live=True)] * 3)
                else:
                    with self.assertRaisesRegex(Failure, f"{case}.*{copy:X} equipped staff {staff:X}") as caught:
                        objects.scenario_sword_box_asks_client(ctx)
                    self.assertNotIsInstance(caught.exception, Inconclusive)
                self.assertFalse(ctx.cleanup_errors)
                ctx.console_on.assert_any_call("", f"{copy:X}.removeitem {staff:X} 1")

    def test_negative_event_checks_require_the_whole_window_even_from_cursor_zero(self):
        ctx = scenario()
        event = dict(seq=0, kind="activate")
        good = dict(next=1, truncated=False, events=[event])
        ctx.player_command.return_value = good
        self.assertEqual(Reporting.engine_events(ctx, "", 0, strict=True), ([event], 1))
        with self.assertRaisesRegex(Inconclusive, "cursor reset"):
            Reporting.engine_events(ctx, "", 2, strict=True)
        for reply in (None, dict(good, events=[]), dict(good, next=True),
                      dict(good, next=2, events=[event, event]), dict(good, events=[dict(seq=0)]),
                      dict(good, events=[dict(event, seq=False)]), dict(next=0, events=[])):
            ctx.player_command.return_value = reply
            with self.subTest(reply=reply), self.assertRaises(Inconclusive):
                Reporting.engine_events(ctx, "", 0, strict=True)

    def test_a_host_hit_is_fatal_even_if_the_guest_is_also_hit(self):
        ctx = scenario()
        ctx.fire_hits.side_effect = [{0x14, 42}, {42}]
        with self.assertRaisesRegex(Failure, "host player"):
            objects.watch_statue(ctx, 99, 42)
        ctx.fire_hits.assert_called_once_with(99)
        self.assertEqual(ownership.statue_hits([42], 42), [])
        self.assertTrue(ownership.burns([dict(effect=77, target=42)], 77))
        self.assertEqual(ownership.burns([dict(effect=77, target=0x14)], 77), [])

    def test_bound_empty_state_is_distinct_from_no_script_reply(self):
        ctx = scenario()
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, state=""), dict(ok=False), None]
        self.assertEqual(objects.script_state(ctx, "", 5, "test"), "")
        self.assertIsNone(objects.script_state(ctx, "", 5, "test"))
        self.assertIsNone(objects.script_state(ctx, "", 5, "test"))
        self.assertEqual(ownership.turned("position03"), "position01")

    def test_ring_requires_a_readable_matching_pose_before_and_after_its_graph_changes(self):
        def ring(angle, graph):
            node = dict(position=[0, 0, 0], rotate=[angle, 0, 0, 0, 1, 0, 0, 0, angle])
            return dict(id=1, base=42, pose={"Ring": node}, graph=graph)

        def compare(host, guest):
            return ownership.ring_pose(dict(host=host, guest=guest), objects.reference_differences, objects.pose_difference)

        for graph in ({}, {"position": 1}):
            ref = ring(1, graph)
            self.assertFalse(compare(ref, ring(1, graph)))
            self.assertIn("turned", " ".join(compare(ref, ring(-1, graph))))
            self.assertIn("graph", " ".join(compare(ref, ring(1, {"position": 2}))))
            with self.assertRaisesRegex(Missing, "guest ring"):
                compare(ref, {})
            with self.assertRaisesRegex(Missing, "rotation"):
                compare(ref, dict(pose={"Ring": {}}))

    def test_pressure_plate_checks_both_transitions_and_releases_on_failure(self):
        for final in ("Waiting", "inTrigger"):
            ctx = scenario()
            ctx.game.return_value.rpc.side_effect = [dict(ok=True, state=state) for state in
                                                    ("Waiting", "Waiting", "inTrigger", final, final, final)]
            if final == "Waiting":
                objects.scenario_plate_counts_client(ctx)
            else:
                ctx.release.side_effect = Failure("release blocked")
                with self.assertRaisesRegex(Failure, "expected waiting"):
                    objects.scenario_plate_counts_client(ctx)
                self.assertEqual(str(ctx.cleanup_errors[0]), "release blocked")
            ctx.press.assert_called_once_with("client", "forward")
            ctx.release.assert_called_once_with("client", "forward")
            self.assertEqual(ctx.both_go.call_args, call(HOME_CELL))

    def test_horse_names_sample_both_games_once_and_reject_two_missing_names(self):
        ctx = scenario()
        ctx.player_command.side_effect = [dict(name="Horse"), dict(name="Horse"), dict(name="Ana's Horse"), dict(name="Ana's Horse")]
        property_use.show_horse(ctx, 1, 2)
        self.assertEqual(ctx.player_command.call_count, 4)
        self.assertTrue(ownership.horse_names(dict(host="Ana", guest="Ben")))
        with self.assertRaises(Missing):
            ownership.horse_names(dict(host=None, guest=None))
        self.assertFalse(ownership.horse_rank(1))
        self.assertTrue(ownership.horse_rank(0))

    def test_room_and_house_need_the_right_owner_and_a_clean_bounty(self):
        self.assertTrue(ownership.rental_line(20, 20))
        self.assertFalse(ownership.rental_line(22, 20))
        self.assertEqual(ownership.seated(dict(furniture=10, has_3d=True)), [])
        self.assertEqual(len(ownership.seated(dict(furniture=0, has_3d=False))), 2)
        self.assertEqual(len(ownership.bounty(dict(before={1: [0, 10]}, after={1: [0, 9], 2: [5, 0]}))), 2)
        self.assertFalse(ownership.bounty(dict(before={}, after={})))
        ctx = scenario()
        ctx.player_command.side_effect = [dict(owner=7), dict(owner=0), dict(owner=0), dict(owner=0)]
        with self.assertRaisesRegex(Failure, "owner 0, expected 7"):
            property_use.owned_on_both(ctx, 5, 7, "bed")
        self.assertEqual(ctx.player_command.call_count, 4)

    def test_only_a_blocked_placement_allows_selecting_another_chest(self):
        ctx = scenario()
        ctx.place_before.side_effect = [Failure("no clear spot"), None]
        self.assertEqual(property_use.reachable_chest(ctx, "", [42, 32]), 42)
        ctx.place_before.side_effect = Failure("game crashed")
        with self.assertRaisesRegex(Failure, "crashed"):
            property_use.reachable_chest(ctx, "", [42, 32])
        ctx.place_before.side_effect = Failure("no clear spot")
        with self.assertRaisesRegex(Inconclusive, "no spot"):
            property_use.reachable_chest(ctx, "", [42, 32])
