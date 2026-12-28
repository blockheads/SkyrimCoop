"""Native observations and one-shot actions in the inventory and ownership stories."""
import unittest
from unittest.mock import Mock, call, patch

from .actions.inventory import InventoryActions
from .actions.play_verbs import PlayerVerbs
from .checks import PLAYERS, equipment as outfits, inventory, items, Missing, ownership
from .common import (
    ACTIVATE_KEY, FIREBOLT, HEIRLOOM, HOME_CELL, IRON_SWORD, MENU_RIGHT_KEY, TAB_KEY,
    WEAPON_DRAWN, WEAPON_SHEATHED,
)
from .errors import Inconclusive, TestFailure
from .reporting import Reporting
from .actions import dropped_sword, dungeon, equipment, inventory as bags, objects, pickup
from .actions.story import StoryActions
from .offline import Failed as Failure, offline
from .scenarios.items import guest_swaps_armor_after_join as armor_swap, sword_box_asks_client as sword_box
from .scenarios.physics import guest_drop_reaches_host as drops, player_equipment_guest as worn


def gold(host, guest):
    return dict(host=host, guest=guest, record=guest)


class Wardrobe:
    """Two games whose copies wear and draw what their owners do, except for one `fault` from the named moment."""

    LYDIA, COPIES = 40, {("host", 0x14): 81, ("guest", 0x14): 82, ("host", 40): 41}

    def __init__(self, fault="", moment=lambda actor: True):
        self.fault, self.moment = fault, moment
        self.worn = {key: [7] for key in self.COPIES}
        self.drawn = dict.fromkeys(self.COPIES, False)
        self.frame, self.menus, self.joined = 0, [], True
        self.ctx = ctx = offline()
        ctx.game.side_effect = lambda who: Mock(read_status=lambda live: self.status(who))
        ctx.console_on.side_effect = self.console
        ctx.give_sword.side_effect = self.give_sword
        ctx.weapon_state.side_effect = lambda who: WEAPON_DRAWN if self.drawn[who, 0x14] else WEAPON_SHEATHED
        ctx.draw.side_effect = lambda who: self.drawn.update({(who, 0x14): True})
        ctx.sheathe.side_effect = lambda who: self.drawn.update({(who, 0x14): False})
        ctx.key_on.side_effect = lambda who, key: self.drawn.update({(who, 0x14): not self.drawn[who, 0x14]})
        ctx.local_player.return_value = dict(equipping=False, unequipping=False)
        ctx.spawn_host_npc.return_value = (self.LYDIA, 5, 41)
        ctx.player_command.side_effect = lambda who, request: setattr(self, "joined", False)
        ctx.player_record.return_value = dict(key="000000000000abcd")
        ctx.joins_picking.side_effect = lambda what, kind, key: setattr(self, "joined", True)
        ctx.game_state.side_effect = lambda who: dict(main_menu=not self.joined, players=[7] if self.joined else [])
        ctx.takes_input.side_effect = lambda who: not self.menus
        ctx.tap_key.side_effect = self.key
        ctx.menu_var.return_value = 2
        ctx.menus.side_effect = lambda who: set(self.menus)
        ctx.open_inventory.side_effect = lambda who, category: PlayerVerbs.open_inventory(ctx, who, category)

    def give_sword(self, who):
        self.ctx.console_on(who, f"player.additem {IRON_SWORD:08X} 1")
        self.ctx.console_on(who, f"player.equipitem {IRON_SWORD:08X}")

    def console(self, who, command):
        ref, verb, item, *_ = command.replace(".", " ").split()
        wears = self.worn[who, 0x14 if ref == "player" else int(ref, 16)]
        item = int(item, 16)
        if verb == "equipitem":
            wears.append(item)
        elif verb != "additem" and item in wears:
            wears.remove(item)

    def key(self, who, key):
        if key == TAB_KEY:
            self.menus = self.menus[:-1] if self.menus else ["TweenMenu"]
        elif key == ACTIVATE_KEY and self.menus[-1] == "TweenMenu":
            self.menus.append("InventoryMenu")
        elif key == ACTIVATE_KEY:
            self.worn[who, 0x14][:] = [7, equipment.HIDE_ARMOR]

    def status(self, who):
        self.frame += 200
        actors = {}
        for (owner, form), copy in self.COPIES.items():
            if owner == who:
                continue
            row = dict(has_3d=True, other_player=form == 0x14, equipped=list(self.worn[owner, form]),
                       weapon_drawn=self.drawn[owner, form])
            if self.fault and self.moment(self):
                if self.fault == "replaced":
                    copy += 100
                elif self.fault == "gone":
                    continue
                else:
                    row.update(self.fault)
            actors[str(copy)] = row
        world = {str(form): dict(equipment=list(self.worn[owner, form]),
                                 state=dict(weapon_state=WEAPON_DRAWN if self.drawn[owner, form] else WEAPON_SHEATHED))
                 for owner, form in self.COPIES if owner == who}
        return dict(player={}, actors=actors, world=world, frames=dict(frames=self.frame), menus=list(self.menus))


class EquipmentEvidence(unittest.TestCase):
    def test_guest_host_and_lydia_each_show_every_change_from_one_input(self):
        duo = Wardrobe()
        worn.run(duo.ctx)
        self.assertFalse(duo.ctx.cleanup_errors)
        duo.ctx.draw.assert_called_once_with("guest")
        self.assertEqual(duo.ctx.key_on.call_args_list, [call("host", "r")] * 2)
        duo.ctx.remove_host_npc.assert_called_once_with(40)
        given = [c.args for c in duo.ctx.console_on.call_args_list if "equipitem" in c.args[1]]
        self.assertEqual(given, [("guest", "player.equipitem 00012EB7"), ("guest", "player.unequipitem 00012EB7"),
                                 ("host", "player.equipitem 00012EB7"), ("host", "00000028.equipitem 00012EB7"),
                                 ("host", "00000028.unequipitem 00012EB7"), ("host", "00000028.equipitem 00012E4D")])

    def test_a_copy_that_misses_a_change_fails_and_an_unreadable_one_is_a_gap(self):
        wears = lambda duo: IRON_SWORD in duo.worn["guest", 0x14]
        was_worn = lambda duo: duo.ctx.draw.called and not wears(duo)
        raised = lambda duo: duo.drawn["guest", 0x14]
        lowered = lambda duo: duo.ctx.draw.called and not raised(duo)
        helmet = lambda duo: equipment.IRON_HELMET in duo.worn["host", 40]
        for fault, moment, problem in (
                (dict(equipped=[7]), wears, "copy 12EB7 equipped False"),
                (dict(equipped=[7, IRON_SWORD]), was_worn, "copy 12EB7 equipped True"),
                (dict(weapon_drawn=False), raised, "drawn False"),
                (dict(weapon_drawn=True), lowered, "drawn True"),
                (dict(equipped=[equipment.IRON_HELMET]), helmet, "copy equipment"),
                (dict(has_3d=False), wears, "model"),
                ("gone", wears, "no copy shown"),
                ("gone", raised, "copy 52 disappeared"),
                ("replaced", lowered, "copy 52 replaced by B6"),
                (dict(equipped=None), wears, None),
                (dict(weapon_drawn=None), raised, None)):
            duo = Wardrobe(fault, moment)
            with (self.subTest(fault=fault, problem=problem),
                  self.assertRaisesRegex(TestFailure, problem or "unreadable") as error):
                worn.run(duo.ctx)
            self.assertEqual(isinstance(error.exception, Inconclusive), problem is None)
            self.assertLessEqual(duo.ctx.draw.call_count, 1)

    def test_the_host_key_must_move_its_own_weapon(self):
        duo = Wardrobe()
        duo.ctx.key_on.side_effect = None
        with self.assertRaisesRegex(Failure, "after 3s.*weapon_state 0, expected 3"):
            worn.host_draws_with_the_r_key(duo.ctx)
        duo.ctx.key_on.assert_called_once_with("host", "r")

    def test_both_games_must_agree_on_the_whole_outfit(self):
        row = dict(owner=[7, 9], copy=[9, 7])
        self.assertEqual(outfits.outfit(row, worn=7), [])
        self.assertEqual(len(outfits.outfit(row, removed=7)), 2)
        self.assertTrue(outfits.outfit(dict(owner=[9], copy=[9]), worn=7))
        self.assertTrue(outfits.outfit(dict(owner=[7], copy=[7, 9]), worn=7))
        self.assertIn("unreadable", " ".join(outfits.outfit(dict(owner=[9]), worn=7)))
        self.assertIn("owner 7 equipped False", " ".join(outfits.outfit(dict(owner=[9], copy=[{}]), worn=7)))
        with self.assertRaises(Missing):
            outfits.outfit(dict(owner=[7]), worn=7)

    def test_the_guest_rejoins_in_iron_then_swaps_to_hide_through_the_menu(self):
        duo = Wardrobe()
        armor_swap.run(duo.ctx)
        self.assertFalse(duo.ctx.cleanup_errors)
        # Pair-2 10:04: leaving restored the guest's own game, never the main menu; the shared leave quits from there.
        duo.ctx.guest_leaves_to_main_menu.assert_called_once_with()
        duo.ctx.joins_picking.assert_called_once_with("joins again", "kept", key="000000000000abcd")
        keys = [c.args[1] for c in duo.ctx.tap_key.call_args_list]
        self.assertEqual(keys, [TAB_KEY, MENU_RIGHT_KEY, ACTIVATE_KEY, MENU_RIGHT_KEY, ACTIVATE_KEY, TAB_KEY, TAB_KEY])
        self.assertEqual([c.args[-1] for c in duo.ctx.select_entry.call_args_list], ["$Apparel", "Hide Armor"])

    def test_hide_must_stay_past_300_frames_without_an_iron_relapse(self):
        for fault, problem in (("", ""), (dict(equipped=[7, equipment.IRON_ARMOR]), "lost|12E49 equipped True"),
                               ("gone", "disappeared"), ("replaced", "replaced")):
            duo = Wardrobe(fault, lambda duo: duo.frame == 800)
            guest = equipment.player_character(duo.ctx, "guest")
            duo.worn["guest", 0x14].append(equipment.HIDE_ARMOR)
            guest.expect_worn(equipment.HIDE_ARMOR)
            swap = dict(instead_of=equipment.IRON_ARMOR)
            with self.subTest(fault=fault):
                if not fault:
                    guest.expect_stays_worn(equipment.HIDE_ARMOR, **swap)
                    self.assertGreater(duo.frame, 700)
                    continue
                with self.assertRaisesRegex(Failure, problem) as error:
                    guest.expect_stays_worn(equipment.HIDE_ARMOR, **swap)
                self.assertNotIsInstance(error.exception, Inconclusive)

    def test_a_gap_in_the_armor_watch_or_a_missing_guest_identity_is_inconclusive(self):
        duo = Wardrobe(dict(equipped=None), lambda duo: duo.frame == 800)
        guest = equipment.player_character(duo.ctx, "guest")
        duo.worn["guest", 0x14].append(equipment.HIDE_ARMOR)
        guest.expect_worn(equipment.HIDE_ARMOR)
        with self.assertRaisesRegex(Inconclusive, "lost a reading"):
            guest.expect_stays_worn(equipment.HIDE_ARMOR, instead_of=equipment.IRON_ARMOR)

        duo = Wardrobe()
        duo.ctx.player_record.return_value = {}
        with self.assertRaisesRegex(Inconclusive, "guest character key"):
            armor_swap.run(duo.ctx)
        duo.ctx.player_command.assert_not_called()
        self.assertEqual(duo.ctx.console_on.call_args, call("guest", "player.removeitem 12E49 1"))
        self.assertNotIn(call("guest", "player.removeitem 13911 1"), duo.ctx.console_on.call_args_list)

    def test_a_failed_swap_still_closes_both_menus_and_takes_the_armor_back(self):
        duo = Wardrobe()
        duo.ctx.select_entry.side_effect = [None, Failure("Hide Armor is absent")]
        with self.assertRaisesRegex(Failure, "absent"):
            armor_swap.run(duo.ctx)
        self.assertEqual(duo.menus, [])
        self.assertEqual([c.args[1] for c in duo.ctx.console_on.call_args_list[-2:]],
                         ["player.removeitem 13911 1", "player.removeitem 12E49 1"])


class Floor:
    """One named sword moving between two bags and two worlds, with one optional fault."""

    REFS = dict(host=51, guest=52)

    def __init__(self, fault=""):
        self.fault = fault
        self.holder, self.lying, self.taker, self.reads = None, False, None, 0
        self.ctx = ctx = offline()
        ctx.heirloom_start.side_effect = lambda: ({"": {9}, "client": {8}}, {"": 0, "client": 2}, {"": 0, "client": 1})
        ctx.heirlooms.side_effect = self.bag
        ctx.player_command.side_effect = self.command
        ctx.activate_on.side_effect = self.activate
        ctx.put_back_heirlooms.side_effect = lambda *start: setattr(self, "holder", None)
        ctx.loose_swords.side_effect = self.loose
        ctx.new_loose_sword.side_effect = lambda who, before: InventoryActions.new_loose_sword(ctx, who, before)
        ctx.item_stacks.side_effect = lambda who, ref: [
            dict(HEIRLOOM, name="") if self.fault == f"plain on the {who}" else HEIRLOOM]
        ctx.body_of.side_effect = self.body

    def bag(self, who):
        return int(who == "guest") + (self.holder == who) + (self.fault == "kept" and self.taker not in (None, who))

    def command(self, who, request):
        if request["cmd"] == "guest_item_count":
            self.reads += 1
            stale = self.fault == "stale record" and self.taker
            return dict(count=None if self.fault == "no record" else 2 + (self.holder == "guest" and not stale))
        if request["cmd"] == "give_item":
            self.holder, self.taker = who, None
            return {}
        self.holder, self.lying, self.dropper = None, True, who
        return dict(object=0 if self.fault == "no drop" else self.REFS[who])

    def activate(self, who, ref):
        assert ref == self.REFS[who]
        self.holder = self.taker = who
        self.lying = False

    def loose(self, who):
        old = {"host": 9, "guest": 8}[who]
        left = self.fault == "left" and self.taker and who != self.taker
        twice = self.fault == "duplicate" and self.lying and who == self.dropper
        return {old: {}, **({self.REFS[who]: {}} if self.lying or left else {}), **({60: {}} if twice else {})}

    def body(self, who, ref):
        fell = self.fault == "fall" and dropped_sword.time.sleep.call_count == 1
        return dict(awake=False, position=[0, 0, 24 if fell else 30])


class DropEvidence(unittest.TestCase):
    def setUp(self):
        seconds = iter(range(1000))
        for patcher in (patch.object(dropped_sword, "played", side_effect=lambda: next(seconds)),
                        patch.object(dropped_sword.time, "sleep")):
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_one_sword_goes_each_way_and_each_player_acts_once(self):
        floor = Floor()
        drops.run(floor.ctx)
        self.assertFalse(floor.ctx.cleanup_errors)
        self.assertEqual(floor.ctx.activate_on.call_args_list, [call("host", 51), call("guest", 52)])
        acts = [c for c in floor.ctx.player_command.call_args_list if c.args[1]["cmd"] != "guest_item_count"]
        self.assertEqual(acts, [call(who, request) for who in ("guest", "host") for request in (
            dict(cmd="give_item", **HEIRLOOM), dict(cmd="drop", item=IRON_SWORD))])
        self.assertEqual(floor.ctx.settled.call_args_list, [call(51)] * 2)
        self.assertEqual(floor.ctx.put_back_heirlooms.call_count, 2)

    def test_each_loss_copy_or_stale_record_is_a_failure(self):
        for fault, taker, problem in (
                ("plain on the host", "host", "name"), ("plain on the guest", "host", "name"),
                ("duplicate", "host", "guest new swords"), ("fall", "host", "fell 6.0"),
                ("kept", "host", "guest 2, expected 1"), ("left", "host", "guest new swords"),
                ("left", "guest", "host new swords"), ("stale record", "guest", "record 2, expected 3")):
            floor = Floor(fault)
            dropper = "guest" if taker == "host" else "host"
            with self.subTest(fault=fault, taker=taker), self.assertRaisesRegex(Failure, problem) as error:
                drops.sword_changes_hands(floor.ctx, dropper=dropper, taker=taker)
            self.assertNotIsInstance(error.exception, Inconclusive)
            floor.ctx.put_back_heirlooms.assert_called_once()

    def test_missing_drop_or_record_is_no_result(self):
        for fault in ("no drop", "no record"):
            floor = Floor(fault)
            with self.subTest(fault=fault), self.assertRaises(Inconclusive):
                drops.sword_changes_hands(floor.ctx, dropper="guest", taker="host")
            floor.ctx.activate_on.assert_not_called()
            floor.ctx.put_back_heirlooms.assert_called_once()

    def test_the_initial_host_drop_and_last_rest_sample_are_judged(self):
        floor = Floor()
        floor.ctx.item_stacks.side_effect = [[dict(HEIRLOOM, name="")], [HEIRLOOM]]
        with self.assertRaisesRegex(Failure, "extra data.*name"):
            drops.sword_changes_hands(floor.ctx, dropper="host", taker="guest")
        floor.ctx.activate_on.assert_not_called()
        floor.ctx.item_stacks.assert_called_once_with("host", 51)

        floor = Floor()
        floor.ctx.body_of.side_effect = [dict(awake=False, position=[0, 0, 30])] * 11 + [
            dict(awake=False, position=[0, 0, 24])]
        with self.assertRaisesRegex(Failure, "fell 6.0"):
            drops.sword_changes_hands(floor.ctx, dropper="host", taker="guest")
        floor.ctx.activate_on.assert_not_called()

    def test_a_lost_body_keeps_an_earlier_fall_and_is_otherwise_a_gap(self):
        for height, kind in ((24, Failure), (30, Inconclusive)):
            floor = Floor()
            at = lambda z: dict(awake=False, position=[0, 0, z])
            sword = dropped_sword.EnchantedSword(floor.ctx, "host", *floor.ctx.heirloom_start())
            sword.refs = Floor.REFS
            floor.ctx.body_of.side_effect = [at(30), at(30), at(height), None]
            with self.subTest(height=height), self.assertRaises(kind) as error:
                sword.expect_rests_in_the_same_place()
            self.assertIs(type(error.exception), kind)
        self.assertEqual(inventory.drift(dict(rest=[0, 0, 30], lowest=[0, 0, 25], farthest=[0, 0, 25], at=1)), [])
        with self.assertRaises(Missing):
            inventory.resting(dict(awake=False))


class PlacedEvidence(unittest.TestCase):
    def placed(self, total, **changes):
        return dict(dict(known=False, native_present=True, native_item=35, native_quantity=1, held=False, carried=0,
                         expected=0, carried_base=total, expected_base=total), **changes)

    def taken(self, total, **changes):
        return self.placed(total, **dict(dict(known=True, present=False, native_present=False, native_item=None,
                                              native_quantity=None, item=35, quantity=1), **changes))

    def test_one_activation_gives_a_placed_item_to_its_taker_alone(self):
        for taker in PLAYERS:
            ctx = offline()
            after = [self.taken(3 + (who == taker)) for who in PLAYERS]
            ctx.player_command.side_effect = [self.placed(3)] * 2 + after
            with self.subTest(taker=taker), patch.object(pickup, "connect") as connect:
                drops.placed_pickup(ctx, taker=taker)
            connect.assert_called_once_with(ctx)
            ctx.activate_on.assert_called_once_with(taker, pickup.PLACED_TANKARD)

    def test_a_wrong_stack_blocks_the_press_and_a_second_gain_fails(self):
        for rows, kind, presses in (([self.placed(3, native_quantity=3)] * 6, Inconclusive, 0),
                                    ([self.placed(3)] * 2 + [self.taken(4)] * 6, Failure, 1),
                                    ([self.placed(3)] * 2 + [self.taken(3, carried=None)] * 6, Inconclusive, 1)):
            ctx = offline()
            ctx.player_command.side_effect = rows
            with self.subTest(kind=kind), patch.object(pickup, "connect"), self.assertRaises(kind) as error:
                drops.placed_pickup(ctx)
            self.assertIs(type(error.exception), kind)
            self.assertEqual(ctx.activate_on.call_count, presses)


class InventoryEvidence(unittest.TestCase):
    def test_purses_on_their_owners_and_the_host_record(self):
        self.assertEqual(inventory.balances(gold(20, 30), {"": 20, "client": 30}), [])
        row = gold(30, 20)
        row["record"] = 30
        self.assertEqual(len(inventory.balances(row, {"": 20, "client": 30})), 3)
        del row["record"]
        with self.assertRaisesRegex(Missing, "guest record"):
            inventory.balances(row)

    def test_chat_needs_a_new_matching_line_even_when_older_lines_scroll_away(self):
        wanted = "Ana spent 30 gold"
        before = ["earlier", wanted]
        for after in (before, ["Ben spent 30 gold"], [wanted, "Ana spent 30 gold twice"]):
            self.assertTrue(inventory.message(inventory.lines_since(before, after), wanted, suffix=True))
        added = inventory.lines_since(before, [wanted, wanted])
        self.assertEqual(added, [wanted])
        self.assertFalse(inventory.message(added, wanted, suffix=True))

    def test_cleanup_takes_only_what_the_scenario_added(self):
        for holder, name in ((0x14, "player"), (0x10FDE5, "10FDE5")):
            ctx = Mock()
            ctx.item_count.side_effect = [5, 2, 1, -1]
            for _ in range(4):
                bags.remove_surplus(ctx, "guest", 0x12E49, 2, holder)
            ctx.console_on.assert_called_once_with("guest", f"{name}.removeitem 12E49 3")
        ctx = Mock(**{"item_count.return_value": None})
        with self.assertRaisesRegex(Inconclusive, "unreadable count"):
            bags.remove_surplus(ctx, "guest", 0x12E49)
        ctx.console_on.assert_not_called()

    def test_a_menu_wait_tells_a_wrong_menu_from_an_unreadable_one(self):
        for opened, menus, verdict in ((True, ["BarterMenu"], None), (False, [], None), (True, [], "FAIL"),
                                       (False, ["BarterMenu"], "FAIL"), (False, None, "INCONCLUSIVE")):
            ctx = offline()
            ctx.game.return_value.read_status.return_value = dict(menus=menus)
            with self.subTest(opened=opened, menus=menus):
                if verdict is None:
                    bags.wait_menu(ctx, "guest", "BarterMenu", opened, 5, description="barter")
                    continue
                with self.assertRaises(TestFailure) as caught:
                    bags.wait_menu(ctx, "guest", "BarterMenu", opened, 5, description="barter")
                self.assertEqual(caught.exception.verdict, verdict)

    def test_renamed_tempered_enchanted_stack_is_compared_field_by_field(self):
        self.assertEqual(inventory.dropped([dict(HEIRLOOM, health=1.409, charge=799.1)], HEIRLOOM), [])
        bad = dict(HEIRLOOM, name="", health=1, enchantment=0, enchant_charge=0, charge=799)
        self.assertEqual(len(inventory.dropped([bad], HEIRLOOM)), 5)
        self.assertTrue(inventory.dropped([], HEIRLOOM))
        with self.assertRaises(Missing):
            inventory.heirloom(dict(HEIRLOOM, health=None), HEIRLOOM)
        ctx = offline()
        ctx.loose_swords.return_value = {8: {}, 9: {}, 10: {}}
        with self.assertRaisesRegex(Failure, "2 new"):
            InventoryActions.new_loose_sword(ctx, "", {8})


class PartyEvidence(unittest.TestCase):
    def test_a_bag_needs_its_owner_and_the_hosts_record(self):
        self.assertFalse(items.held(gold(1, 0), host=1, guest=0))
        self.assertEqual(len(items.held(dict(host=0, guest=1, record=0), host=1, guest=1)), 2)
        with self.assertRaisesRegex(Missing, "record"):
            items.held(dict(host=0, guest=0, record=None), host=0, guest=0)
        self.assertTrue(items.held(dict(host=1, guest=0, record=None), host=0, guest=0))  # a violation outlives a gap

    def test_a_party_item_is_one_marked_item_each(self):
        mark = [dict(name="[Q] Golden Claw", count=1)]
        row = dict(counts=gold(1, 1), stacks=dict(host=mark, guest=mark))
        self.assertFalse(items.party_item(row, "Golden Claw"))
        for stacks in ([], [dict(name="", count=1)], [dict(name="[Q] Golden Claw", count=2)], mark * 2):
            problems = items.party_item(dict(row, stacks=dict(host=mark, guest=stacks)), "Golden Claw")
            self.assertIn("guest stacks", " ".join(problems))
        self.assertTrue(items.party_item(dict(row, counts=gold(1, 2)), "Golden Claw"))
        # A wrong name is reported although the other bag cannot be read.
        unread = dict(row, stacks=dict(host=None, guest=[dict(name="Golden Claw", count=1)]))
        self.assertIn("guest stacks", " ".join(items.party_item(unread, "Golden Claw")))
        with self.assertRaises(Missing):
            items.party_item(dict(row, stacks=dict(host=mark, guest=None)), "Golden Claw")

    def test_a_present_is_one_more_for_each_and_unmarked(self):
        self.assertFalse(items.one_more_each(gold(3, 1), gold(2, 0)))
        self.assertEqual(len(items.one_more_each(gold(2, 2), gold(2, 0))), 3)
        with self.assertRaises(Missing):
            items.one_more_each(gold(3, 1), dict(host=2, guest=None, record=0))
        self.assertFalse(items.unmarked(dict(host=[], guest=[dict(name="", count=1)])))
        self.assertTrue(items.unmarked(dict(host=[], guest=[dict(name="[Q] Skooma", count=1)])))

    def test_a_quest_counts_both_bags(self):
        self.assertFalse(items.quest_count(gold(1, 1) | {"global": 2.0}, host=1, guest=1))
        self.assertTrue(items.quest_count(gold(1, 1) | {"global": 1.0}, host=1, guest=1))
        self.assertTrue(items.quest_count(gold(1, 0) | {"global": 2.0}, host=1, guest=1))
        for value in (None, False):
            with self.assertRaises(Missing):
                items.quest_count(gold(0, 0) | {"global": value}, host=0, guest=0)

    def test_alias_and_drop_quest_must_hold_the_reference(self):
        self.assertFalse(inventory.alias_holds({"ref": 123}, 123))
        self.assertTrue(inventory.alias_holds({"ref": 124}, 123))
        aliases = {"1": [[42, "Bystander"]], "2": [[42, "Item"]]}
        self.assertEqual(items.drop_quest(aliases, 42), 2)
        self.assertTrue(items.holds_drop(aliases, 43))
        with self.assertRaises(Missing):
            items.holds_drop({"1": None}, 42)

    def test_category_and_card_match_the_right_trader_and_positive_price(self):
        names = ["Belethor", "WEAPONS", "Ana", "WEAPONS"]
        self.assertEqual(items.category_index(names, ("Ana", "WEAPONS")), 3)
        self.assertTrue(items.category_shown(names[:-1], ("Ana", "WEAPONS")))
        sword = "[Q] Iron Sword"
        self.assertFalse(items.card(dict(card=sword, price=32.0), sword))
        self.assertEqual(len(items.card(dict(card="Iron Sword", price=0), sword)), 2)
        with self.assertRaises(Missing):
            items.card(dict(card="Iron Sword", price=True), sword)

    def test_a_trade_changes_one_purse_and_the_record_of_the_guests(self):
        self.assertFalse(items.purse_change(gold(50, 58), gold(50, 50), host=0, guest=8))
        self.assertTrue(items.purse_change(gold(58, 58), gold(50, 50), host=0, guest=8))
        self.assertTrue(items.purse_change(dict(host=50, guest=58, record=50), gold(50, 50), host=0, guest=8))
        with self.assertRaises(Missing):
            items.purse_change(gold(50, 58), dict(host=None, guest=50), host=0, guest=8)
        self.assertTrue(items.funded(gold(500, 499), 500))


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
        copy, staff, sword = 0xFF000042, objects.HALLDIR_STAFF, objects.RED_EAGLE_SWORD
        actor = dict(player=True, state=dict(hands=[0, 7]))
        for case in ("clean", "no staff", "truncated", "insertion", "return"):
            ctx = offline()
            ctx.client_on_host.return_value = copy
            ctx.worlds.return_value = ({"20": {}, str(copy): actor}, {"20": actor})
            inserted = lambda: ctx.activate_on.call_count == 1
            ctx.door_state.side_effect = lambda game, ref: objects.DOOR_OPEN if inserted() else objects.DOOR_CLOSED
            ctx.ref_enabled.side_effect = lambda game, ref: (ref == objects.SWORD_IN_STONE) == inserted()

            def carried(item):
                given = call("guest", f"player.additem {item:08X} 1") in ctx.console_on.call_args_list
                return int(given and not (item == sword and inserted()))

            def held(game, holder, item):
                self.assertEqual(holder, 0x14)
                return carried(item) if game == "guest" else 0

            def command(game, request):
                self.assertEqual(game, "host")
                if request["cmd"] == "guest_item_count":
                    lost = case == "no staff" and request["item"] == staff
                    return dict(count=0 if lost else carried(request["item"]))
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
            ctx.player_command.side_effect = command
            ctx.engine_events = Reporting.engine_events.__get__(ctx)
            with self.subTest(case=case):
                if case == "no staff":
                    with self.assertRaisesRegex(Inconclusive, f"host's record hold 1 of {staff:X}"):
                        sword_box.run(ctx)
                    ctx.activate_on.assert_not_called()
                elif case == "truncated":
                    with self.assertRaisesRegex(Inconclusive, "truncated=True"):
                        sword_box.run(ctx)
                elif case == "clean":
                    sword_box.run(ctx)
                    self.assertEqual(ctx.activate_on.call_args_list, [call("guest", objects.SWORD_BOX),
                                                                     call("guest", objects.SWORD_IN_STONE)])
                    record = call("host", dict(cmd="guest_item_count", item=sword))
                    self.assertEqual(ctx.player_command.call_args_list.count(record), 3)
                    self.assertEqual(ctx.worlds.call_args_list, [call(live=True)] * 3)
                else:
                    with self.assertRaisesRegex(Failure, f"host event {11 if case == 'insertion' else 14}: "
                                                         f"guest copy {copy:X} equipped staff {staff:X}") as caught:
                        sword_box.run(ctx)
                    self.assertNotIsInstance(caught.exception, Inconclusive)
                    self.assertEqual(ctx.activate_on.call_count, 1 if case == "insertion" else 2)
                self.assertFalse(ctx.cleanup_errors)
                ctx.console_on.assert_any_call("guest", f"player.removeitem {staff:08X} 1")
                self.assertEqual({row.args[0] for row in ctx.console_on.call_args_list}, {"guest"})
                self.assertEqual(ctx.both_go.call_args, call(HOME_CELL))

    def test_negative_event_checks_require_the_whole_window_even_from_cursor_zero(self):
        ctx = offline()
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
        ctx = offline()
        ctx.fire_hits.side_effect = [{0x14, 42}, {42}]
        with self.assertRaisesRegex(Failure, "host player"):
            objects.watch_statue(ctx, 99, 42)
        ctx.fire_hits.assert_called_once_with(99)
        self.assertEqual(ownership.statue_hits([42], 42), [])
        self.assertTrue(ownership.burns([dict(effect=77, target=42)], 77))
        self.assertEqual(ownership.burns([dict(effect=77, target=0x14)], 77), [])

    def test_bound_empty_state_is_distinct_from_no_script_reply(self):
        ctx = offline()
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, state=""), dict(ok=False), None]
        self.assertEqual(objects.script_state(ctx, "", 5, "test"), "")
        for _ in range(2):
            with self.assertRaises(Inconclusive):
                objects.script_state(ctx, "", 5, "test")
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

    def test_the_trip_removes_firebolt_only_if_it_taught_it(self):
        # Stopped before the spell step, the cleanup's removespell failed.
        for knew, knows, removed in ((False, False, False), (False, True, True), (True, True, False)):
            ctx = offline()
            ctx.player_cell.return_value = 1
            ctx.container_items.return_value, ctx.menus.return_value = {}, set()
            ctx.player_snapshot.return_value = {}
            ctx.has_spell.side_effect = [knew, knows]
            with self.subTest(knew=knew, knows=knows), dungeon.dungeon_trip(ctx):
                pass
            self.assertEqual(call("guest", f"player.removespell {FIREBOLT:08X}") in ctx.console_on.call_args_list, removed)

    def test_pressure_plate_checks_both_transitions_and_releases_on_failure(self):
        def cross(ctx):
            with dungeon.dungeon_trip(ctx) as trip:
                trip.go_to_barrow()
                trip.guest_crosses_plate()
                trip.expect_guest_plate_quiet()

        for final in ("Waiting", "inTrigger"):
            ctx = offline()
            ctx.player_cell.side_effect = lambda game: 2 if ctx.both_go.called else 1
            ctx.container_items.return_value, ctx.menus.return_value = {}, set()
            ctx.player_snapshot.return_value = {}
            ctx.plate_state.side_effect = lambda game: StoryActions.plate_state(ctx, game)
            ctx.game.return_value.rpc.side_effect = [dict(ok=True, state=state) for state in
                                                    ("Waiting", "Waiting", "inTrigger", final, final, final)]
            with self.subTest(final=final):
                if final == "Waiting":
                    cross(ctx)
                    self.assertFalse(ctx.cleanup_errors)
                    self.assertEqual([row.args[0] for row in ctx.game.call_args_list],
                                     ["host", "guest", "host", "host", "guest"])
                else:
                    ctx.release.side_effect = Failure("release blocked")
                    with self.assertRaisesRegex(Failure, "expected waiting"):
                        cross(ctx)
                    self.assertEqual([str(error) for error in ctx.cleanup_errors], ["release blocked"])
                ctx.press.assert_called_once_with("guest", "forward")
                ctx.release.assert_called_once_with("guest", "forward")
                self.assertEqual(ctx.both_go.call_args, call(HOME_CELL))
