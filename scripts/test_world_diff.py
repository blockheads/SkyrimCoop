"""The duo's comparison must catch state differences without mistaking inventory delta bookkeeping for contents."""
import ast
import math
import unittest
import copy
from collections import Counter
from pathlib import Path

from coop_harness import common
from coop_harness.common import log_time
from coop_harness.checks import Missing
from coop_harness.comparisons import actor_world
from coop_harness import smoothness
from coop_harness.common import FORM_TYPE_NAMES
from coop_harness.comparisons import CreatedKey, add_to_trails, compare_actors, dialogue_differences, compare_reference, loose_items, lost_items, pose_difference, reference_differences, refused_replays, world_differences, world_rows


EXPL_TYPE = next(k for k, v in FORM_TYPE_NAMES.items() if v == "EXPL")


def compared(host, guest):
    return [(row.label, row.fields, row.loosened) for row in world_rows({host["id"]: host}, {guest["id"]: guest})]


def only_pair(host, guest):
    """The fields apart in a world of this one reference."""
    [fields] = world_differences({host["id"]: host}, {guest["id"]: guest}).values()
    return fields


class Constants(unittest.TestCase):
    def test_no_name_in_common_is_assigned_twice(self):
        # A second assignment silently replaces the first for every module that imports the name.
        body = ast.parse(Path(common.__file__).read_text()).body
        targets = [target for node in body if isinstance(node, (ast.Assign, ast.AnnAssign))
                   for target in (node.targets if isinstance(node, ast.Assign) else [node.target])]
        names = Counter(name.id for target in targets for name in ast.walk(target)
                        if isinstance(name, ast.Name) and isinstance(name.ctx, ast.Store))
        names.update(node.name for node in body if isinstance(node, (ast.FunctionDef, ast.ClassDef)))
        self.assertGreater(len(names), 100)
        self.assertEqual([name for name, count in names.items() if count > 1], [])


class NodeComparison(unittest.TestCase):
    def test_a_plate_pressed_on_one_game_only_differs(self):
        def plate(z):
            return {"id": 0xFDA6B, "type": 24, "base": 0x1A4BB, "changes": 0x800000, "position": [-1121.0, -2566.0, 266.0],
                    "pose": {"PressurePlate01": {"position": [-1121.0, -2566.0, z], "rotate": [1.0] + [0.0] * 8}}}
        self.assertIn("pose", reference_differences(plate(265.8), plate(263.0)))
        self.assertEqual(reference_differences(plate(265.8), plate(265.0)), {})

    def test_a_drawn_part_may_turn_as_far_as_the_body_it_moves(self):
        """A door loaded open rests 0.0114 rad short of one that swung open, in vanilla too (form-state.md)."""
        def leaf(turn):
            c, s = math.cos(turn), math.sin(turn)
            return {"object07": dict(position=[0.0, 0.0, 0.0], rotate=[c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0])}
        self.assertEqual(pose_difference(leaf(0.0), leaf(0.0114)), "")
        self.assertIn("object07 turned", pose_difference(leaf(0.0), leaf(0.03)))


class ContainerComparison(unittest.TestCase):
    def test_equal_contents_with_different_inventory_delta_records(self):
        self.assertEqual(reference_differences({"items": {15: 3}, "changes": 0x40},
                                              {"items": {15: 3}, "changes": 0x60}), {})

    def test_inventory_difference_is_still_reported(self):
        differences = reference_differences({"items": {15: 3}, "changes": 0x40},
                                            {"items": {15: 4}, "changes": 0x60})
        self.assertIn("items", differences)

    def test_other_record_rows_are_still_reported(self):
        self.assertIn("changes", reference_differences({"items": {}, "changes": 0x40},
                                                       {"items": {}, "changes": 0x80}))

    def test_inventory_flags_without_a_contents_snapshot_are_still_reported(self):
        self.assertIn("changes", reference_differences({"changes": 0x40}, {"changes": 0x60}))

    def test_a_reference_deleted_on_both_games_may_differ_only_in_the_stamped_owner_and_disabled_bit(self):
        # The bottle 33288 taken; the guest's game disabled it and stamped its owner.
        host = {"type": 46, "flags": 0x29, "owner": None, "has_3d": False, "collision": None}
        guest = {"type": 46, "flags": 0x829, "owner": 0x35D44, "has_3d": False, "collision": None}
        self.assertEqual(reference_differences(host, guest), {})
        # Deleted on one game only, a model still shown, or any other bit: still differences.
        self.assertIn("flags", reference_differences(host, dict(guest, flags=0x809)))
        self.assertEqual(set(reference_differences(host, dict(guest, has_3d=True))), {"has_3d"})
        body = {"motion": "dynamic", "position": [0, 0, 0], "rotate": [1, 0, 0, 0, 1, 0, 0, 0, 1]}
        self.assertEqual(reference_differences(host, dict(guest, collision=[body])), {"collision": "0 bodies vs 1"})
        self.assertEqual(set(reference_differences(host, dict(guest, flags=0x839))), {"flags"})
        self.assertEqual(set(reference_differences(host, dict(guest, scale=2.0))), {"scale"})

    def test_a_reference_deleted_on_both_games_may_differ_in_the_stamped_owners_record_only(self):
        # The bottle 33288, changes 0x2 vs 0x402 (kItemExtraData on the guest).
        host = {"type": 46, "flags": 0x29, "changes": 0x2, "items": {}}
        guest = {"type": 46, "flags": 0x29, "changes": 0x402, "items": {}}
        self.assertEqual(reference_differences(host, guest), {})
        # Other record bits, contents, and a reference deleted on one game only still differ.
        self.assertIn("changes", reference_differences(host, dict(guest, changes=0x412)))
        self.assertIn("items", reference_differences(host, dict(guest, items={"64B36": 1})))
        self.assertIn("changes", reference_differences(dict(host, flags=0x9), guest))

    def test_the_masked_record_bit_still_lets_a_one_sided_pose_be_compared(self):
        # Only 0x400 in 'changes': masked to 0, it still says the pose is to be read.
        node = {"Bottle": {"position": [0, 0, 0], "rotate": [1, 0, 0, 0, 1, 0, 0, 0, 1]}}
        host = {"type": 46, "flags": 0x29, "changes": 0, "pose": {}}
        guest = {"type": 46, "flags": 0x29, "changes": 0x400, "pose": node}
        self.assertEqual(set(reference_differences(host, guest)), {"pose"})

    def test_a_lock_record_on_one_game_while_the_locks_agree_is_not_a_difference(self):
        # guest-trips-platform-guard (12-18 11:02): five doors with kLockExtra on the host only, their locks equal.
        lock = {"locked": False, "level": 0}
        self.assertEqual(reference_differences({"lock": lock, "changes": 0x1000}, {"lock": dict(lock), "changes": None}), {})
        self.assertEqual(reference_differences({"changes": 0x1000}, {"lock": lock}), {})

    def test_a_fade_free_enable_on_the_host_only_is_not_a_difference(self):
        # Rack activators ACD7F, ACD81, B6F6A (ACTI 8AF59) carry kDisableFade
        # (0x8000000) on the host only, which their script enabled without a fade.
        self.assertEqual(reference_differences({"flags": 0x8400809}, {"flags": 0x400809}), {})
        self.assertEqual(reference_differences({"flags": 0x8400009, "changes": 0x1}, {"flags": 0x400009}), {})
        # The disabled bit or any other still differs.
        self.assertEqual(set(reference_differences({"flags": 0x8400809}, {"flags": 0x400009})), {"flags"})

    def test_bit_8_on_an_activator_reference_is_not_a_difference(self):
        # Created ACTI E2FF9, flags 0x400808 vs 0x400908.
        acti = next(k for k, v in FORM_TYPE_NAMES.items() if v == "ACTI")
        self.assertEqual(reference_differences({"type": acti, "flags": 0x400808}, {"type": acti, "flags": 0x400908}), {})
        # Any other bit on an activator, and bit 8 on a door, static or light, still differ.
        self.assertEqual(set(reference_differences({"type": acti, "flags": 0x400808}, {"type": acti, "flags": 0x400008})), {"flags"})
        for name in ("DOOR", "STAT", "LIGH"):
            kind = next(k for k, v in FORM_TYPE_NAMES.items() if v == name)
            self.assertEqual(set(reference_differences({"type": kind, "flags": 0x400808}, {"type": kind, "flags": 0x400908})), {"flags"})

    def test_a_move_record_where_both_games_hold_the_reference_in_one_place_is_not_a_difference(self):
        # 35516, 6201819, 620181A with changes 0x2 on the host only, no place apart.
        place = {"position": [20990.0, -45200.0, 30.0], "rotation": [0.0, 0.0, 1.5]}
        self.assertEqual(reference_differences({**place, "changes": 0x2}, {**place, "changes": None}), {})
        turned = dict(place, rotation=[0.0, 0.0, 1.5 + 2 * math.pi])
        self.assertEqual(reference_differences({**place, "changes": 0x2}, {**turned, "changes": None}), {})
        # Apart, or a place unread on one game: the record and the place still differ.
        apart = dict(place, position=[20990.0, -45200.0, -80.0])
        self.assertEqual(set(reference_differences({**place, "changes": 0x2}, {**apart, "changes": None})), {"position", "changes"})
        self.assertEqual(set(reference_differences({**place, "changes": 0x2}, {"changes": None})) & {"changes"}, {"changes"})
        # Other record bits still differ.
        self.assertEqual(set(reference_differences({**place, "changes": 0x2 | 0x40}, {**place, "changes": None})), {"changes"})

    def test_a_lock_record_beside_another_lock_is_still_reported(self):
        differences = reference_differences({"lock": {"locked": True, "level": 50}, "changes": 0x1000},
                                            {"lock": {"locked": False, "level": 50}})
        self.assertEqual(set(differences), {"lock", "changes"})

    def test_the_hosts_leveled_roll_with_the_same_items_is_not_a_difference(self):
        # End comparisons in towns: 0x8000000 (16128) on the host's containers only, the guest given its items.
        self.assertEqual(reference_differences({"items": {15: 3}, "changes": 0x8000020},
                                              {"items": {15: 3}, "changes": 0x20}), {})

    def test_the_leveled_roll_with_other_items_is_still_reported(self):
        differences = reference_differences({"items": {15: 3}, "changes": 0x8000020}, {"items": {15: 2}, "changes": 0x20})
        self.assertIn("items", differences)
        self.assertIn("changes", differences)


class ClosedContainers(unittest.TestCase):
    """An ordinary chest no guest has open: only empty or not (the prompt's "Empty") is compared."""

    @staticmethod
    def chest(items, changes=0x20, ref_id=0x13092, kind=28):
        return {"id": ref_id, "type": kind, "base": 0x845, "position": [0, 0, 0], "items": items, "changes": changes}

    def test_the_hosts_stock_in_a_closed_chest_passes_while_both_show_loot_and_is_counted(self):
        # The host's cleanup refilled C2CE8; both copies still hold 434370.
        host, guest = self.chest({0x6A0C2: 1, 0x2E4E2: 1}, 0x8000020), self.chest({0x6A0C2: 1})
        self.assertEqual(compare_reference(host, guest), ({}, ["closed chest, other items"]))

    def test_loot_on_one_game_and_an_empty_copy_on_the_other_is_still_a_difference(self):
        # Barrel 13092, 4 of 64B3F on the host; the guest's prompt said Empty.
        host, guest = self.chest({0x64B3F: 4}, 0x8000000), self.chest({}, None)
        self.assertEqual(reference_differences(host, guest), {"items": "not empty vs empty"})
        self.assertEqual(reference_differences(guest, host), {"items": "empty vs not empty"})
        self.assertEqual(reference_differences(self.chest({0x64B3F: 0}), guest), {})

    def test_bodies_and_created_or_open_chests_still_compare_items(self):
        host, guest = self.chest({15: 3}), self.chest({15: 2})
        for change in (dict(type=62), dict(id=0xFF000123)):
            with self.subTest(change=change):
                self.assertIn("items", reference_differences(dict(host, **change), dict(guest, **change)))
        # While a guest has a chest open, every chest is compared item for item.
        self.assertIn("items", reference_differences(host, guest, chests_open=True))
        self.assertIn("items", world_differences({0x13092: host}, {0x13092: guest}, chests_open=True)["13092 (CONT 845)"])
        self.assertEqual(world_differences({0x13092: host}, {0x13092: guest}), {})
        # Other record bits are still compared on a closed chest.
        self.assertIn("changes", reference_differences(self.chest({15: 3}, 0x40), self.chest({15: 3}, 0x80)))


class LooseClutter(unittest.TestCase):
    """A placed item lies where the other game's does, as any body: up to BODY_TOLERANCE apart."""
    LADLE = {"id": 0x32AFE, "base": 0x319E5, "type": 32, "cell": 0x32AE7, "flags": 0, "position": [2623.0, 1985.0, 7043.0],
             "rotation": [0.0, 0.0, 1.0],
             "collision": [{"node": "WoodenLadle01", "in_world": True, "motion": 2, "position": [2623.0, 1985.0, 7043.0],
                            "rotation": [0.0, 0.0, 0.0, 1.0]}]}

    def test_a_ladle_moved_on_one_game_is_a_difference_beyond_what_a_rest_may_lie_apart(self):
        def moved(by):
            place = [2623.0 + by, 1985.0, 7043.0]
            return {**self.LADLE, "position": place, "collision": [{**self.LADLE["collision"][0], "position": place}]}
        self.assertEqual(reference_differences(self.LADLE, moved(1.5)), {})
        self.assertEqual(reference_differences(self.LADLE, moved(5.0)).keys(), {"position", "collision"})
        # Pushed: one game's move record says no more than the place does.
        for record in (0x2, 0x4):
            self.assertEqual(reference_differences({**self.LADLE, "changes": record}, moved(1.5)), {})
            self.assertIn("changes", reference_differences({**self.LADLE, "changes": record}, moved(5.0)))
            self.assertEqual(reference_differences({**self.LADLE, "changes": record | 0x40}, moved(1.5)).keys(), {"changes"})

    def test_a_gem_that_fell_from_its_holder_on_one_game_only_is_named(self):
        def gem(z):  # free on both games
            place = [-169.0, -1084.0, z]
            return {"id": 0xE6075, "base": 0x2E4E3, "type": 52, "cell": 0x32AE7, "flags": 0, "changes": 0x2, "position": place,
                    "position_3d": place, "rotation": [0.0, 0.0, 0.0], "collision": [
                        {"node": "SoulGemPettyDummy01", "in_world": True, "motion": 2, "position": place, "rotation": [0.0, 0.0, 0.0, 1.0]}]}
        self.assertEqual(FORM_TYPE_NAMES[gem(0)["type"]], "SLGM")
        self.assertLessEqual({"position", "position_3d", "collision"}, set(reference_differences(gem(128.0), gem(0.0))))
        self.assertEqual(reference_differences(gem(128.0), gem(126.5)), {})

    def test_only_where_the_warehouses_falling_key_is_goes_uncompared(self):
        def key(z, ref=0xFC860, **extra):
            place = [278.0, -1314.0, z]
            return {**self.LADLE, "id": ref, "base": 0x612B8, "type": next(k for k, v in FORM_TYPE_NAMES.items() if v == "KEYM"),
                    "position": place, "position_3d": place, "collision": [
                        {"node": "KeyHanging01", "in_world": True, "motion": 2, "position": place, "rotation": [0.0, 0.0, 0.0, 1.0]}], **extra}
        self.assertEqual(reference_differences(key(192.0), key(-1889.0)), {})
        self.assertIn("position", reference_differences(key(192.0, 0xFC861), key(-1889.0, 0xFC861)))
        self.assertEqual(reference_differences(key(192.0), key(-1889.0, flags=0x800)).keys(), {"flags"})
        self.assertIn("collision", reference_differences(key(192.0), key(-1889.0, collision=[])))

    def test_a_ladle_whose_body_left_the_world_on_one_game_is_still_reported(self):
        body = {**self.LADLE["collision"][0], "in_world": False}
        self.assertIn("collision", reference_differences(self.LADLE, {**self.LADLE, "collision": [body]}))

    def test_a_ladle_with_another_body_on_one_game_is_still_reported(self):
        extra = {**self.LADLE["collision"][0], "node": "WoodenLadle01:1"}
        self.assertIn("collision", reference_differences(self.LADLE, {**self.LADLE, "collision": [self.LADLE["collision"][0], extra]}))

    def test_a_ladle_taken_on_one_game_is_still_reported(self):
        self.assertIn("flags", reference_differences(self.LADLE, {**self.LADLE, "flags": 0x800}))

    def test_a_ladle_on_one_game_only_is_still_reported(self):
        self.assertEqual(len(world_differences({self.LADLE["id"]: self.LADLE}, {})), 1)

    def test_where_a_taken_item_lay_is_compared_only_while_a_game_still_shows_it(self):
        gone = {**self.LADLE, "collision": [], "has_3d": False, "flags": 0x82B, "changes": 0x1}
        host, guest = {**gone, "taken_by": 2}, {**gone, "flags": 0x2B, "position": [2628.0, 1985.0, 7043.0], "rotation": [0.4, 0.0, 1.3]}
        self.assertEqual(reference_differences(host, guest), {})
        self.assertEqual(reference_differences(gone, guest).keys(), {"position", "rotation"})  # nobody took it
        self.assertIn("position", reference_differences(host, {**guest, "has_3d": True}))
        self.assertIn("position", reference_differences(host, {**guest, "flags": 0}))

    def test_where_an_item_a_script_disabled_lay_is_compared_only_while_a_game_still_shows_it(self):
        host = {**self.LADLE, "collision": [], "has_3d": False, "flags": 0x809}
        guest = {**host, "position": [2628.0, 1985.0, 7043.0], "rotation": [0.4, 0.0, 1.3]}
        self.assertEqual(reference_differences(host, guest), {})
        self.assertIn("position", reference_differences(host, {**guest, "has_3d": True}))
        self.assertIn("position", reference_differences(host, {**guest, "flags": 0x9}))
        chest = dict(type=next(k for k, v in FORM_TYPE_NAMES.items() if v == "CONT"))  # enabled again, it stands there
        self.assertIn("position", reference_differences({**host, **chest}, {**guest, **chest}))

    def test_an_item_gone_from_both_games_is_lost_unless_taken(self):
        lies = {self.LADLE["id"]: {**self.LADLE, "has_3d": True}}
        items = loose_items(lies, lies)
        def lost(host=(), guest=()):
            gone = {**self.LADLE, "collision": [], "has_3d": False, "flags": 0x82B}
            return len(lost_items(items, *({gone["id"]: {**gone, **dict(row)}} for row in (host, guest))))
        self.assertEqual(lost(), 1)
        self.assertEqual(lost(host={"taken_by": 0}), 0)  # the host's own player is 0
        self.assertEqual(lost(host={"taken_by": 0}, guest={"flags": 0x9}), 1)  # the guest's was never removed
        self.assertEqual(lost(host={"has_3d": True}), 0)
        self.assertEqual(lost(guest={"has_3d": True}), 0)
        self.assertEqual(lost({"flags": 0x809}, {"flags": 0x809}), 0)  # a script's disable, on both
        self.assertEqual(lost({"flags": 0x809}), 1)
        self.assertEqual(lost_items(items, {}, {}), [])  # its cell is not loaded

    def test_a_created_items_place_is_still_compared(self):
        dropped = {**self.LADLE, "id": 0xFF000901}
        self.assertIn("position", reference_differences(dropped, {**dropped, "position": [2700.0, 1985.0, 7043.0]}))

    def test_a_keyframed_objects_place_is_still_compared(self):
        door = {**self.LADLE, "collision": [{**self.LADLE["collision"][0], "motion": 4}]}
        self.assertIn("position", reference_differences(door, {**door, "position": [2700.0, 1985.0, 7043.0]}))


class Scenery(unittest.TestCase):
    """Critters, fish, their markers and plants' sway are each game's own (one-simulator.md, piece 10); state stays
    compared."""
    MOTH = {"id": 0xFF000A01, "base": 0xB97AF, "type": 24, "cell": 0x3C, "flags": 0, "position": [100.0, 200.0, 300.0],
            "scripts": ["Critter"], "on_path": True, "changes": 0x80000000}
    SALMON = {"id": 0x10C3BA, "base": 0x10C3BA, "type": 24, "cell": 0x9732, "flags": 0, "position": [10.0, 20.0, 30.0],
              "scripts": ["FXfakeCritterScript"]}
    MARKER = {"id": 0xFF000A02, "base": 0xC2D47, "type": 32, "cell": 0x3C, "flags": 0, "position": [5.0, 5.0, 5.0]}
    PHEASANT = {"id": 0x38BE6, "base": 0x38B0C, "type": 39, "cell": 0x133C6, "flags": 0, "changes": 0x2, "position": [1.0, 1.0, 1.0],
                "pose": {"b_Lower": {"position": [1.0, 1.0, 1.0], "rotate": [1.0] + [0.0] * 8}}}
    CABBAGE = {"id": 0x6A0BB, "base": 0x64B3F, "type": 32, "cell": 0x133C6, "flags": 0, "position": [0.0, 0.0, 0.0]}

    def test_a_moth_on_one_game_only_is_not_a_difference(self):
        self.assertEqual(world_differences({self.MOTH["id"]: self.MOTH}, {}), {})

    def test_a_critters_marker_on_one_game_only_is_not_a_difference(self):
        self.assertEqual(world_differences({}, {self.MARKER["id"]: self.MARKER}), {})

    def test_a_fish_elsewhere_is_not_a_difference(self):
        moved = {**self.SALMON, "position": [500.0, 20.0, 30.0]}
        self.assertEqual(world_differences({self.SALMON["id"]: self.SALMON}, {moved["id"]: moved}), {})

    def test_a_fish_whose_script_only_one_game_reads_is_still_left_out(self):
        bare = {key: value for key, value in self.SALMON.items() if key != "scripts"}
        moved = {**bare, "position": [500.0, 20.0, 30.0]}
        self.assertEqual(world_differences({self.SALMON["id"]: self.SALMON}, {moved["id"]: moved}), {})

    def test_a_plants_sway_is_not_a_difference(self):
        turned = {**self.PHEASANT, "pose": {"b_Lower": {"position": [1.0, 1.0, 1.0], "rotate": [0.0, 1.0] + [0.0] * 7}}}
        self.assertEqual(world_differences({self.PHEASANT["id"]: self.PHEASANT}, {turned["id"]: turned}), {})

    def test_a_hanging_plants_bodies_swung_differently_are_not_a_difference(self):
        # Lucan's pheasants, b_Upper and b_Lower within a unit, turned.
        body = {"node": "b_Upper", "in_world": True, "motion": 2, "position": [-340.0, -2.0, 167.0], "rotation": [0.0, 0.0, 0.0, 1.0]}
        swung = {**body, "position": [-339.0, -2.0, 168.0], "rotation": [0.0, 0.3, 0.0, 0.95]}
        host, guest = {**self.PHEASANT, "collision": [body]}, {**self.PHEASANT, "collision": [swung]}
        self.assertEqual(world_differences({host["id"]: host}, {guest["id"]: guest}), {})
        moved = {**body, "position": [-300.0, -2.0, 167.0]}
        self.assertIn("collision", only_pair(host, {**guest, "collision": [moved]}))

    def test_a_harvested_plant_is_still_a_difference(self):
        picked = {**self.PHEASANT, "flags": 0x2000}
        self.assertIn("flags", only_pair(self.PHEASANT, picked))

    def test_a_moved_cabbage_is_still_a_difference(self):
        moved = {**self.CABBAGE, "position": [40.0, 0.0, 0.0]}
        self.assertIn("position", only_pair(self.CABBAGE, moved))

    def test_a_created_item_on_one_game_is_reported_whatever_the_other_game_has_under_its_id(self):
        # Created ids are each game's own: here a host moth has the guest item's id.
        item = {"id": 0xFF000A01, "base": 0x64B3F, "type": 32, "cell": 0x3C, "flags": 0, "position": [1.0, 2.0, 3.0]}
        self.assertEqual(list(world_differences({self.MOTH["id"]: self.MOTH}, {item["id"]: item}).values()), [{"present": "client only"}])

    def test_an_explosions_debris_is_not_a_difference(self):
        # A created explosion's AddOnNode43 pieces 100 units apart.
        boom = {"id": 0xFF00089E, "base": 0x88109, "type": EXPL_TYPE, "cell": 0x3C, "flags": 0, "changes": 2, "position": [4928.0, 992.0, -224.0],
                "pose": {"AddOnNode43": {"position": [4758.0, 879.0, -443.0], "rotate": [1.0] + [0.0] * 8}}}
        flown = {**boom, "id": 0xFF000901, "pose": {"AddOnNode43": {"position": [4928.0, 992.0, -224.0], "rotate": [1.0] + [0.0] * 8}}}
        # Its debris spheres' bodies apart too.
        sphere = {"node": "cSphere01", "in_world": True, "motion": 2, "position": [4644.0, 1472.0, -495.0], "rotation": [0.0, 0.0, 0.0, 1.0]}
        boom["collision"] = [sphere]
        flown["collision"] = [{**sphere, "position": [4608.0, 1460.0, -496.0], "rotation": [0.0, 0.3, 0.0, 0.95]}]
        self.assertEqual(world_differences({boom["id"]: boom}, {flown["id"]: flown}), {})
        elsewhere = {**flown, "position": [5928.0, 992.0, -224.0]}
        self.assertNotEqual(world_differences({boom["id"]: boom}, {elsewhere["id"]: elsewhere}), {})

    def test_a_cabbage_on_one_game_only_is_still_a_difference(self):
        self.assertEqual(list(world_differences({self.CABBAGE["id"]: self.CABBAGE}, {}).values()), [{"present": "host only"}])


class RestingBodies(unittest.TestCase):
    """A body nobody moved, or asleep on both games, may lie a little apart. What was let pass is counted."""
    # The Bannered Mare's hanging plant C9FE7, asleep on both games and moved by
    # neither, its b_Lower 2.2 units apart (each game settles the chain itself after a load: physics.md, "The plant").
    # Its first body is the fixed root, so the rule reads them all.
    HANGING = {"id": 0xC9FE7, "base": 0x38B0C, "type": 39, "cell": 0x1605E, "flags": 0, "position": [-612.0, -353.0, 270.0],
               "rotation": [0.0, 0.0, 0.0], "moved": False,
               "pose": {"b_Lower": {"position": [-612.0, -353.0, 234.0], "rotate": [1.0] + [0.0] * 8}},
               # Its bodies as world_state lists them: the fixed root first, then the two links.
               "collision": [{"node": "b_Neck", "in_world": True, "motion": 5, "awake": False,
                              "position": [-614.0, -353.0, 267.0], "rotation": [0.0, 0.0, 0.0, 1.0]},
                             {"node": "b_Upper", "in_world": True, "motion": 2, "awake": False,
                              "position": [-612.0, -353.0, 250.0], "rotation": [0.0, 0.0, 0.0, 1.0]},
                             {"node": "b_Lower", "in_world": True, "motion": 3, "awake": False,
                              "position": [-612.0, -353.0, 234.0], "rotation": [0.0, 0.0, 0.0, 1.0]}]}

    def hanging(self, z, turn=0.0, moved=False, pose_z=None):
        lower = {**self.HANGING["collision"][2], "position": [-612.0, -353.0, z], "rotation": [turn, 0.0, 0.0, (1 - turn * turn) ** 0.5]}
        pose = {"b_Lower": {"position": [-612.0, -353.0, pose_z if pose_z is not None else z], "rotate": [0.5] + [0.0] * 8}}
        return {**self.HANGING, "moved": moved, "collision": [*self.HANGING["collision"][:2], lower], "pose": pose}

    def test_an_unmoved_body_within_four_units_any_turn_agrees_and_is_counted(self):
        host, guest = {**self.HANGING, "changes": 0x400}, {**self.hanging(236.2, turn=0.6), "changes": 0x400}
        self.assertEqual(compared(host, guest), [("C9FE7 (FLOR 38B0C)", {}, ["unmoved, 2.2 units and 74° apart"])])

    def test_a_reference_with_only_fixed_bodies_is_never_compared_loosely(self):
        fixed = [{**body, "motion": 5} for body in self.HANGING["collision"]]
        host = {**self.HANGING, "collision": fixed}
        guest = {**host, "collision": [*fixed[:2], {**fixed[2], "position": [-612.0, -353.0, 236.2]}]}
        self.assertIn("collision", reference_differences(host, guest))

    def test_an_unmoved_body_that_agrees_strictly_is_not_counted(self):
        self.assertEqual(compared(self.HANGING, dict(self.HANGING)), [("C9FE7 (FLOR 38B0C)", {}, [])])

    def test_an_unmoved_body_beyond_four_units_is_still_a_difference(self):
        far = self.hanging(229.0)
        self.assertIn("collision", reference_differences(self.HANGING, far))

    def test_an_unmoved_reference_placed_elsewhere_is_still_a_difference(self):
        # The Bannered Mare's coin bag D790C: (342, -407) on the host, (-59, -445) on the guest.
        elsewhere = {**self.HANGING, "position": [-212.0, -353.0, 270.0]}
        self.assertIn("position", reference_differences(self.HANGING, elsewhere))

    def test_an_unmoved_body_out_of_the_world_on_one_game_is_still_a_difference(self):
        gone = {**self.HANGING, "collision": [*self.HANGING["collision"][:2], {**self.HANGING["collision"][2], "in_world": False}]}
        self.assertIn("collision", reference_differences(self.HANGING, gone))

    def test_a_moved_body_two_units_apart_still_fails(self):
        # Moved this session (one game wrote to it or holds its track): today's limits, its nodes' pose included.
        for host_moved, guest_moved in ((True, False), (False, True), (True, True)):
            with self.subTest(host=host_moved, guest=guest_moved):
                host, guest = {**self.HANGING, "moved": host_moved}, self.hanging(236.2, moved=guest_moved)
                [(_, fields, loosened)] = compared(host, guest)
                self.assertIn("collision", fields)
                self.assertEqual(loosened, [])

    # A created ladle at rest in one place on both games, its
    # node turned 6.0 and 6.8 degrees apart.
    @staticmethod
    def ladle(ref_id, degrees=0.0, x=-314.0, awake=False):
        c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        rotate = [c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0]
        half = math.radians(degrees) / 2
        return {"id": ref_id, "base": 0x319E5, "type": 32, "cell": 0x32AE7, "flags": 0, "changes": 0x2,
                "position": [x, 2073.0, 6980.0], "rotation": [0.0, 0.0, 0.0], "moved": True,
                "pose": {"WoodenLadle01": {"position": [x, 2073.0, 6980.0], "rotate": rotate}},
                "collision": [{"node": "WoodenLadle01", "in_world": True, "motion": 2, "awake": awake,
                               "position": [x, 2073.0, 6980.0], "rotation": [0.0, 0.0, math.sin(half), math.cos(half)]}]}

    def test_a_body_asleep_on_both_games_may_turn_up_to_thirty_degrees_and_is_counted(self):
        host, guest = self.ladle(0xFF00083F), self.ladle(0xFF000DBC, degrees=21.2)
        self.assertEqual([row[1:] for row in compared(host, guest)], [({}, ["both asleep, 0.0 units and 21° apart"])])

    def test_a_drawn_part_far_from_its_root_turns_with_its_body(self):
        def fish(degrees):  # 9780D: its drawn part is 27 units from the root that its body moves
            row = self.ladle(0x9780D, degrees)
            root = row["pose"]["WoodenLadle01"]
            c, s = root["rotate"][0], root["rotate"][3]
            row["pose"]["WoodenLadle01:0"] = {**root, "position": [-314.0 + 27 * c, 2073.0 + 27 * s, 6980.0]}
            return row
        self.assertEqual([row[1:] for row in compared(fish(0), fish(12))], [({}, ["both asleep, 0.0 units and 12° apart"])])
        self.assertEqual(only_pair(fish(0), fish(40)).keys(), {"pose", "collision"})

    def test_a_body_may_lie_up_to_two_units_apart_asleep_or_awake(self):
        for awake in (False, True):
            with self.subTest(awake=awake):
                host = self.ladle(0x32AFE)
                self.assertEqual([row[1:] for row in compared(host, self.ladle(0x32AFE, x=-312.6, awake=awake))], [({}, [])])
                self.assertLessEqual({"position", "collision"},
                                     only_pair(host, self.ladle(0x32AFE, x=-311.0, awake=awake)).keys())

    def test_a_body_asleep_on_both_games_turned_further_fails_with_its_angle_and_states(self):
        host, guest = self.ladle(0xFF00083F), self.ladle(0xFF000DBC, degrees=32.0)
        fields = only_pair(host, guest)
        self.assertIn("(32.0°)", fields["pose"])
        self.assertIn("(asleep vs asleep)", fields["pose"])
        self.assertIn("(asleep vs asleep)", fields["collision"])

    def test_a_body_awake_on_one_game_or_further_apart_keeps_todays_limits(self):
        # 3 units apart a created twin does not even pair (resting places within 2): one game's only.
        for guest, expected in ((self.ladle(0xFF000DBC, degrees=7.0, awake=True), ("pose", "(asleep vs awake)")),
                                (self.ladle(0xFF000DBC, degrees=7.0, x=-311.0), ("present", "host only"))):
            with self.subTest(expected=expected):
                (_, fields, loosened), *_ = compared(self.ladle(0xFF00083F), guest)
                self.assertIn(expected[1], fields[expected[0]])
                self.assertFalse(loosened)

    def test_a_row_without_the_moved_reading_is_compared_strictly(self):
        host = {key: value for key, value in self.HANGING.items() if key != "moved"}
        self.assertIn("collision", reference_differences(host, self.hanging(236.2)))


class HangingMace(unittest.TestCase):
    @staticmethod
    def mace(degrees):
        angle = math.radians(degrees)
        nodes = [("Base01", 5), ("Pin", 4), *[(f"Link{i:02d}", 3) for i in range(11, 0, -1)], ("Mace01", 2)]
        positions = [[0, 0, 0], [0, -141, 36]]
        positions.extend([0, 12 * i * math.sin(angle), -12 * i * math.cos(angle)] for i in range(12))
        bodies = [dict(node=node, motion=motion, position=p, rotation=[0, 0, 0, 1], in_world=True, awake=False)
                  for (node, motion), p in zip(nodes, positions)]
        return dict(id=0x2464D, base=0x1B3C0, type=24, moved=False, position=[0, 0, 0], collision=bodies)

    def test_two_solo_rest_angles_agree_after_the_swing_and_are_counted(self):
        # Greatest and least y of ten solo swings. Each player lost 32.08 health.
        host, guest = self.mace(-5.64), self.mace(3.58)
        self.assertEqual(compared(host, guest), [("2464D (ACTI 1B3C0)", {}, ["unmoved, 21.2 units and 0° apart"])])

    def test_only_a_complete_sleeping_mace_hanging_from_the_same_anchor(self):
        host = self.mace(-1.85)
        for i, change in [(0, dict(position=[3, 0, 0])), (1, dict(position=[3, -141, 36])),
                          (2, dict(position=[3, 0, 0])), (5, dict(position=[7, 0, -36])),
                          (6, dict(in_world=False)), (7, dict(awake=True)), (8, dict(awake=None)),
                          (9, dict(motion=4)), (10, dict(node="Other")), (-1, dict(position=[0, 4, -129]))]:
            with self.subTest(i=i, change=change):
                guest = self.mace(1.86)
                guest["collision"][i].update(change)
                self.assertIn("collision", reference_differences(host, guest))
        guest = self.mace(1.86)
        for change in [dict(moved=True), dict(moved=None), dict(collision=guest["collision"][:-1])]:
            self.assertIn("collision", reference_differences(host, guest | change))
        self.assertIn("collision", reference_differences(host | dict(base=99), guest | dict(base=99)))
        self.assertIn("collision", reference_differences(self.mace(-6), self.mace(6)))


class DeathDropSword(unittest.TestCase):
    """A death drop and its twin, the same sword at rest."""
    HOST = {"id": 0xFF00087D, "base": 0x12EB7, "type": 41, "cell": 0x32AE7, "flags": 0x100008, "owner": 7, "changes": 0x446,
            "position": [-183.0, 2022.0, 7049.0], "position_3d": [-183.0, 2022.0, 7049.0], "rotation": [1.81, -0.32, 1.97],
            "pose": {"Weapon  (00012EB7)": {"position": [-178.0, 2028.0, 6978.0], "rotate": [1.0] * 9}},
            "collision": [{"node": "Weapon  (00012EB7)", "in_world": True, "motion": 3, "position": [-178.0, 2028.0, 6978.0],
                           "rotation": [0.6, -0.8, 0.0, 0.0]}]}
    GUEST = {"id": 0xFF000837, "base": 0x12EB7, "type": 41, "cell": 0x32AE7, "flags": 0x8, "owner": 7, "changes": 0x46,
             "position": [-178.0, 2028.0, 6978.0], "position_3d": [-178.0, 2028.0, 6978.0], "rotation": [-3.1, 0.0, -1.8],
             "pose": {"IronLongSword01": {"position": [-178.0, 2028.0, 6978.0], "rotate": [1.0] * 9}},
             "collision": [{"node": "IronLongSword01", "in_world": True, "motion": 3, "position": [-178.0, 2028.0, 6978.0],
                            "rotation": [0.6, -0.8, 0.0, 0.0]}]}

    def differences(self, host=None, guest=None):
        host, guest = {**self.HOST, **(host or {})}, {**self.GUEST, **(guest or {})}
        return world_differences({host["id"]: host}, {guest["id"]: guest})

    def test_one_sword_at_one_place_agrees(self):
        self.assertEqual(self.differences(), {})

    def test_a_missing_owner_is_reported(self):
        differences = self.differences(guest={"owner": None})
        self.assertEqual([list(fields) for fields in differences.values()], [["owner"]])

    def test_a_body_elsewhere_is_two_swords(self):
        body = {**self.GUEST["collision"][0], "position": [-100.0, 2028.0, 6978.0]}
        self.assertEqual(len(self.differences(host={"collision": [body]})), 2)

    def test_a_second_sword_is_reported(self):
        second = {**self.GUEST, "id": 0xFF000838, "position": [0.0, 0.0, 0.0], "collision": []}
        differences = world_differences({self.HOST["id"]: self.HOST}, {self.GUEST["id"]: self.GUEST, second["id"]: second})
        self.assertEqual([fields for fields in differences.values()], [{"present": "client only"}])


class RefusedReplays(unittest.TestCase):
    LINES = ["[2026-10-30 09:32:29.656] [debug] Copy 846DE refused replayed action 959FE 'turnStop' (weapon state 0)",
             "[2026-10-30 09:32:29.784] [debug] Copy 846DE refused replayed action 959FE 'turnStop' (weapon state 0)",
             "[2026-10-30 09:32:30.001] [debug] Copy FF000847 refused replayed action 489F1 '' (weapon state 0)",
             "[2026-10-30 09:32:30.100] [debug] Copy FF000847 took replayed action 489F1 'DialogueGeneric' 2 graph updates late",
             "not a log line"]

    def test_counts_each_copy_and_animation_since_the_scenario_began(self):
        self.assertEqual(refused_replays(self.LINES, log_time("2026-10-30 09:32:29.700")),
                         {(0x846DE, "turnStop"): 1, (0xFF000847, "489F1"): 1})


class DialogueDifferences(unittest.TestCase):
    A = [[0x10, 0x20, "I could help you get the claw back."], [0x11, 0x21, "Wait, you mean this golden claw?"]]
    B = [[0x12, 0x22, "Goodbye."]]

    @staticmethod
    def entry(t, options, speaker=7, **fields):
        return {"t": int(t * 1e6), "menu": True, "speaker": speaker, "shown": True, "options": options, "cursor": 0,
                "info": 0, **fields}

    def test_a_guest_trailing_by_less_than_the_grace_agrees(self):
        host = [self.entry(0, self.A), self.entry(5, self.B)]
        guest = [self.entry(0.2, self.A), self.entry(5.5, self.B)]
        self.assertEqual(dialogue_differences(host, guest, int(10e6)), [])

    def test_a_guest_list_a_step_behind_is_reported_once(self):
        host = [self.entry(0, self.A), self.entry(5, self.B)]
        guest = [self.entry(0.2, self.A)]
        found = dialogue_differences(host, guest, int(10e6))
        self.assertEqual([(field, round(at, 1)) for at, field, _, _ in found], [("options", 5.0)])

    def test_each_players_own_line_instead_of_the_partys_list_is_reported(self):
        found = dialogue_differences([self.entry(0, self.A[:1])], [self.entry(0, self.A[1:])], int(3e6))
        self.assertEqual([field for _, field, _, _ in found], ["options"])

    def test_hidden_lists_are_compared_only_by_being_hidden(self):
        host = [self.entry(0, self.A, shown=False)]
        guest = [self.entry(0, self.B, shown=False)]
        self.assertEqual(dialogue_differences(host, guest, int(5e6)), [])
        found = dialogue_differences(host, [self.entry(0, self.A)], int(5e6))
        self.assertEqual([field for _, field, _, _ in found], ["shown"])

    def test_each_menus_own_hover_is_not_compared(self):
        self.assertEqual(dialogue_differences([self.entry(0, self.A, cursor=1)], [self.entry(0, self.A)], int(5e6)), [])

    def test_two_conversations_are_not_compared(self):
        self.assertEqual(dialogue_differences([self.entry(0, self.A, speaker=7)], [self.entry(0, self.B, speaker=8)],
                                              int(5e6)), [])


class CurrentActorLinks(unittest.TestCase):
    # Keep Skyrim form numbers separate from network subjects.
    def setUp(self):
        def player(role, number):
            return {"player": True, "role": role, "identity": {"name": "Prisoner"},
                    "mod": {"session_id": (1 << 32) + number, "life": 1}}

        self.worlds = {"host": {"20": player("own", 1), "4278192186": player("copy", 2)},
                       "client": {"20": player("own", 2), "4278192190": player("copy", 1)}}

    def problems(self):
        return " | ".join(detail for _, detail in compare_actors(self.worlds))

    def test_matches_owners_by_subject_instead_of_native_reference_number(self):
        self.assertEqual(self.problems(), "")

    def test_a_player_copy_s_noise_is_compared_on_the_host_only(self):
        # The host's player 50, the guest's copy of it 0, as designed (37711's
        # hook refuses noise on a player's copy; on a guest the only read of it, 37774, is hidden).
        self.worlds["host"]["20"]["state"] = {"noise": 50}
        self.worlds["client"]["4278193590"] = self.worlds["client"].pop("4278192190") | {"state": {"noise": 0}}
        self.assertEqual(self.problems(), "")
        self.worlds["client"]["20"]["state"] = {"noise": 50}  # the guest's: the host's NPCs detect its copy
        self.worlds["host"]["4278192186"]["state"] = {"noise": 0}
        self.assertIn("state.noise", self.problems())
        self.worlds["client"]["20"]["state"] = {"noise": 0}

    def test_an_npc_copy_s_noise_is_its_own_timer_but_its_gaze_and_hostility_still_compare(self):
        # Delphine 50 on the host, 10 on the guest's copy.
        npc = {"player": False, "identity": {"name": "Delphine"}, "mod": {"session_id": (1 << 63) + 9, "life": 1}}
        ai = {"head_track": [20], "combat": 0, "combat_target": 0, "in_combat": False}
        self.worlds["host"]["4278192196"] = npc | {"role": "own", "state": {"noise": 50}, "ai_state": ai}
        self.worlds["client"]["4278193596"] = npc | {"role": "copy", "state": {"noise": 10}, "ai_state": dict(ai)}
        self.assertEqual(self.problems(), "")
        for field, value in (("head_track", [4278192186]), ("in_combat", True), ("combat", 1)):
            self.worlds["client"]["4278193596"]["ai_state"] = dict(ai, **{field: value})
            self.assertIn(f"ai_state.{field}", self.problems())

    def test_a_combat_state_is_compared_exactly(self):
        # Scan of 12-16..19 end states: native-mounts' Bandit Chief searching (2) on the host, fighting (1) on its copy.
        npc = {"player": False, "identity": {"name": "Bandit Chief"}, "mod": {"session_id": (1 << 63) + 9, "life": 1}}
        for owner, shown, reported in ((2, 1, True), (0, 1, True), (1, 1, False)):
            self.worlds["host"]["4278192196"] = npc | {"role": "own", "ai_state": {"combat": owner}}
            self.worlds["client"]["4278193596"] = npc | {"role": "copy", "ai_state": {"combat": shown}}
            self.assertEqual("ai_state.combat" in self.problems(), reported)

    def test_a_dead_body_may_keep_its_weapon_drawn_on_one_game(self):
        for dead in (True, False):
            npc = {"player": False, "identity": {"name": "Wolf"}, "mod": {"session_id": (1 << 63) + 9, "life": 2}}
            for game, role, state, drawn in (("host", "own", 0, False), ("client", "copy", 3, True)):
                self.worlds[game]["4278193624"] = npc | {
                    "role": role, "state": {"dead": dead, "weapon_state": state, "weapon_drawn": drawn, "hands": state}}
            with self.subTest(dead=dead):
                problems = self.problems()
                self.assertEqual("state.weapon_state" in problems, not dead)
                self.assertEqual("state.weapon_drawn" in problems, not dead)
                self.assertIn("state.hands", problems)  # the rest stays compared

    def test_a_regen_delay_is_compared_while_its_owner_s_regen_runs(self):
        # A wolf dead in the loaded game, owner 1.97, copy 0. 38785 runs no regen for the dead.
        # A living wolf the harness froze (kProcessMe cleared), owner 2.64, copy 0.
        regen = lambda delay: {"stamina_regen": {"delay": delay, "damaged": True, "rate": 10.25}}
        for dead, processed, reported in ((True, True, False), (False, False, False), (False, True, True)):
            npc = {"player": False, "identity": {"name": "Wolf"},
                   "mod": {"session_id": (1 << 63) + 9, "life": 2, "process_me": processed}}
            with self.subTest(dead=dead, processed=processed):
                self.worlds["host"]["4278193624"] = npc | {"role": "own", "state": {"dead": dead}, "values": regen(1.97)}
                self.worlds["client"]["4278193626"] = npc | {"role": "copy", "state": {"dead": dead}, "values": regen(0.0)}
                self.assertEqual("stamina_regen.delay" in self.problems(), reported)
        self.worlds["client"]["4278193626"]["values"]["stamina_regen"]["damaged"] = False  # the rest stays compared
        self.worlds["host"]["4278193624"]["state"] = self.worlds["client"]["4278193626"]["state"] = {"dead": True}
        self.assertIn("stamina_regen.damaged", self.problems())

    def test_an_ordinary_npc_copy_s_stamina_delay_is_its_own_but_a_player_s_or_a_mount_s_is_compared(self):
        # Orgnar alive and updated in both games, owner 2.30, copy 0.0. Only
        # 38461 counts it down for 38459, which a copy never runs, and 42350 flashes it for the player's controlling actor.
        regen = lambda delay, health=0.0: {"stamina_regen": {"delay": delay, "damaged": True, "rate": 1.05},
                                           "health_regen": {"delay": health}}
        for player, mount, host, guest, reported in (
                (False, False, 2.3, 0.0, False), (True, False, 2.3, 0.0, True), (False, True, 2.3, 0.0, True),
                (False, None, 2.3, 0.0, True), (False, False, None, 0.0, True), (False, False, 2.3, "x", True),
                (False, False, float("nan"), 0.0, True), (False, False, True, 0.0, True),
                (False, False, 0.0, False, True), (False, False, 0.6, True, True), (False, False, None, None, True),
                (False, False, "bad", "bad", True), (False, False, float("inf"), float("inf"), True)):
            identity = {"name": "Orgnar"} | ({} if mount is None else {"mount": mount})
            row = {"player": player, "identity": identity,
                   "mod": {"session_id": (1 << 63) + 11, "life": 2, "process_me": True}, "state": {"dead": False}}
            with self.subTest(player=player, mount=mount, host=host, guest=guest):
                self.worlds["host"]["4278193630"] = row | {"role": "own", "values": regen(host, 2.3)}
                self.worlds["client"]["4278193632"] = row | {"role": "copy", "values": regen(guest)}
                problems = self.problems()
                self.assertEqual("stamina_regen.delay" in problems, reported)
                self.assertIn("health_regen.delay", problems)  # only the measured field
        self.worlds["client"]["4278193632"]["values"] = regen(0.0) | {"stamina_regen": {"delay": 0.0, "damaged": False, "rate": 1.05}}
        self.worlds["host"]["4278193630"]["values"] = regen(2.3)
        self.worlds["host"]["4278193630"]["identity"] = self.worlds["client"]["4278193632"]["identity"] = {"name": "Orgnar", "mount": False}
        self.assertIn("stamina_regen.damaged", self.problems())

    def test_empty_or_partial_world_is_no_comparison(self):
        actor = self.worlds["host"]["20"]
        actor["placement"] = dict(position=[0, 0, 0], rotation=[0, 0, 0])
        self.assertIs(actor_world("host", {"world": {"20": actor}})["20"], actor)
        for malformed in (None, {}, {"world": {}}, {"world": {"20": actor | dict(mod={})}},
                          {"world": {"20": actor | dict(role="")}}, {"world": {"20": actor | dict(placement={})}}):
            with self.subTest(malformed=malformed), self.assertRaises(Missing):
                actor_world("host", malformed)

    def test_a_copy_without_a_subject_is_reported_even_if_the_expected_pair_exists(self):
        stray = copy.deepcopy(self.worlds["host"]["4278192186"])
        stray["mod"].update(session_id=-1, life=0)
        self.worlds["host"]["33"] = stray
        self.assertIn("copy without a party subject", self.problems())

    def test_a_new_life_cannot_be_paired_to_the_previous_copy(self):
        self.worlds["host"]["20"]["mod"]["life"] = 2
        self.assertIn("life", self.problems())

    def test_an_extra_copy_cannot_disappear_in_the_subject_lookup(self):
        self.worlds["client"]["90"] = copy.deepcopy(self.worlds["client"]["4278192190"])
        self.assertIn("duplicate", self.problems())

    def test_a_second_owner_does_not_replace_the_required_copy(self):
        self.worlds["client"]["4278192190"]["role"] = "own"
        self.assertIn("no copy", self.problems())


class PoseVisibility(unittest.TestCase):
    def worlds(self, owner_visible=True, copy_visible=True, player=False):
        actor = {"role": "own", "player": player, "identity": {"name": "Lydia"},
                 "animation": {"idle": 0xA8524},
                 "pose": {"head": 88.0, "pelvis": 70.0, "floor_gap": 0.0, "skeleton": 0.0},
                 "mod": {"session_id": 3, "life": 1,
                         "pose_visibility": {"was_in_frustum": owner_visible}}}
        duplicate = copy.deepcopy(actor)
        duplicate["role"] = "copy"
        duplicate["pose"]["head"] = 122.0
        duplicate["mod"]["pose_visibility"]["was_in_frustum"] = copy_visible
        return {"host": {"100": actor}, "client": {"200": duplicate}}

    def test_culled_owner_skeleton_is_a_stale_observation(self):
        self.assertEqual(compare_actors(self.worlds(owner_visible=False)), [])

    def test_npc_names_use_the_pools_case_insensitive_equality(self):
        worlds = self.worlds(owner_visible=False)
        worlds["client"]["200"]["identity"]["name"] = "lydia"
        self.assertEqual(compare_actors(worlds), [])

    def test_different_resolved_npc_names_are_still_reported(self):
        worlds = self.worlds(owner_visible=False)
        worlds["host"]["100"]["identity"]["name"] = "Bandit Chief"
        worlds["client"]["200"]["identity"]["name"] = "bandit outlaw"
        self.assertTrue(any("identity.name" in key for key, _ in compare_actors(worlds)))

    def test_a_culled_skeleton_is_stale_though_was_in_frustum_says_seen(self):
        # kWasInFrustum is refreshed only by ProcessTracking; the 3D's kNotVisible is the frame's truth.
        worlds = self.worlds()
        worlds["host"]["100"]["mod"]["pose_visibility"]["drawn"] = False
        self.assertEqual(compare_actors(worlds), [])
        worlds["host"]["100"]["mod"]["pose_visibility"]["drawn"] = True
        self.assertTrue(any("pose.head" in key for key, _ in compare_actors(worlds)))

    def test_culled_copy_skeleton_is_a_stale_observation(self):
        self.assertEqual(compare_actors(self.worlds(copy_visible=False)), [])

    def test_visible_pose_mismatch_is_still_reported(self):
        self.assertTrue(any("pose.head" in key for key, _ in compare_actors(self.worlds())))

    def test_animation_is_still_checked_when_bones_are_culled(self):
        worlds = self.worlds(owner_visible=False)
        worlds["client"]["200"]["animation"]["idle"] = 0
        self.assertEqual([key.rsplit(" ", 1)[-1] for key, _ in compare_actors(worlds)], ["animation.idle"])

    def test_a_players_copy_not_drawn_is_a_stale_observation(self):
        # The guest's player's copy read head 81 for 3.7 s after a
        # landing, culled on the host, while its graph matched its owner's on every update (524 compared).
        self.assertEqual(compare_actors(self.worlds(copy_visible=False, player=True)), [])

    def test_a_players_body_is_checked_whenever_its_copy_is_drawn(self):
        # Its own game reads its body as it stands, in first person too: only the copy's side can be stale.
        self.assertTrue(any("pose.head" in key for key, _ in compare_actors(self.worlds(False, True, player=True))))
        self.assertTrue(any("pose.head" in key for key, _ in compare_actors(self.worlds(player=True))))


class CopyOnOwnersTrail(unittest.TestCase):
    """A walking copy trails its owner by its interpolation delay (Stump 45-55
    units behind, 1-8 units off a place his owner passed)."""
    def worlds(self, owner_at, copy_at):
        owner = {"role": "own", "player": False, "identity": {"name": "Stump"}, "placement": {"position": owner_at},
                 "mod": {"session_id": 14, "life": 1}}
        duplicate = copy.deepcopy(owner)
        duplicate["role"], duplicate["placement"]["position"] = "copy", copy_at
        return {"host": {"124459": owner}, "client": {"124459": duplicate}}

    def test_a_copy_where_its_owner_was_is_behind_not_apart(self):
        worlds = self.worlds([100.0, 0.0, 0.0], [5.0, 0.0, 0.0])
        self.assertTrue(any("placement.position" in key for key, _ in compare_actors(worlds)))
        self.assertEqual(compare_actors(worlds, {("host", 14): [dict(position=[0.0, 0.0, 0.0]), dict(position=[50.0, 0.0, 0.0])]}), [])

    def test_a_copy_a_second_late_on_the_route_stays_apart_every_sample(self):
        # The owner runs 150 units/s along x; its copy follows the same route a full second behind.
        trails, apart = {}, []
        for step in range(30):
            now = step * 0.1
            worlds = self.worlds([150.0 * now + 150.0, 0.0, 0.0], [150.0 * now, 0.0, 0.0])
            recent = add_to_trails(trails, worlds, now)
            apart.append(any("placement.position" in key for key, _ in compare_actors(worlds, recent)))
        self.assertTrue(all(apart))

    def test_a_copy_facing_as_its_owner_did_is_behind_not_apart(self):
        # Frodnar turned at his mill, his copy 27 degrees behind him in every reading.
        for faces, apart in ((3.59, False), (2.6, True)):
            worlds = self.worlds([0.0, 0.0, 0.0], [0.0, 0.0, 0.0])
            for world, yaw in (("host", 3.11), ("client", faces)):
                worlds[world]["124459"]["placement"]["rotation"] = [0.0, 0.0, yaw]
            trail = {("host", 14): [dict(position=[0.0, 0.0, 0.0], rotation=[0.0, 0.0, yaw]) for yaw in (3.5, 3.3, 3.11)]}
            self.assertTrue(any("placement.rotation" in key for key, _ in compare_actors(worlds)))
            self.assertEqual(any("placement.rotation" in key for key, _ in compare_actors(worlds, trail)), apart)

    def test_a_copy_off_its_owners_path_is_apart(self):
        worlds = self.worlds([100.0, 0.0, 0.0], [5.0, 80.0, 0.0])
        self.assertTrue(any("placement.position" in key
                            for key, _ in compare_actors(worlds, {("host", 14): [dict(position=[0.0, 0.0, 0.0]), dict(position=[50.0, 0.0, 0.0])]})))


class Smoothness(unittest.TestCase):
    """coop_harness/smoothness.py: speeds per engine frame, so uneven frames moving evenly in time read as smooth."""

    @staticmethod
    def entries(who, moves, frames):
        x, out, t = 0.0, [], 0.0
        for f, (move, dt) in enumerate(zip(moves, frames)):
            out.append({"kind": "pos", "game": "", "who": who, "f": f, "time": t, "dt": dt * 1000, "pos": [x, 0.0, 0.0], "yaw": 0.0})
            x += move
            t += dt
        return out

    def test_even_motion_over_uneven_frames_is_smooth(self):
        frames = [0.010, 0.024] * 20
        path = smoothness.series(self.entries("a", [300 * dt for dt in frames], frames), "", "a")
        self.assertEqual(smoothness.roughness(smoothness.frame_speeds(path, lag=1))["median"], 0.0)

    def test_a_step_off_by_a_third_every_other_frame_is_rough(self):
        frames = [1 / 60] * 40
        moves = [5.0 * (1.33 if i % 2 else 1.0) for i in range(40)]
        found = smoothness.roughness(smoothness.frame_speeds(smoothness.series(self.entries("a", moves, frames), "", "a")))
        self.assertGreater(found["median"], 0.1)

    def test_a_copy_behind_its_owner_tracks_at_its_delay(self):
        frames = [1 / 60] * 120
        owner = smoothness.series(self.entries("owner", [5.0] * 120, frames), "", "owner")
        copy = [(f, t + 0.1, dt, p, y) for f, t, dt, p, y in owner]
        found = smoothness.tracking(owner, copy)
        self.assertEqual(found["delay_ms"], 100)
        self.assertLess(found["mean"], 0.5)

    def test_message_bytes_per_second(self):
        before = (9, 0, 0, {"sent RequestActorSample bytes": {"count": 5, "sum": 300}})
        after = (11, 0, 0, {"sent RequestActorSample bytes": {"count": 65, "sum": 7500}})
        self.assertEqual(smoothness.message_bytes(before, after)["RequestActorSample"],
                         {"bytes_s": 3600, "count_s": 30.0, "bytes_each": 120.0})

    @staticmethod
    def posed(frames, feet_at, yaw_at=lambda f: 0.0):
        """A drawn actor running along x, its left foot at feet_at(frame) ahead of its root (its heading's forward)."""
        rows = []
        for f in range(frames):
            x, yaw = 5.0 * f, yaw_at(f)
            ahead = lambda units: [x + units * math.sin(yaw), units * math.cos(yaw), 0.0]
            rows.append({"f": f, "time": f / 60, "dt": 16.7, "pos": [x, 0.0, 0.0], "yaw": yaw, "root": [x, 0.0, 0.0],
                         "cull": [True, 7, True], "feet": [ahead(feet_at(f)), ahead(0.0)]})
        return rows

    def test_frozen_feet_count_as_held_however_long(self):
        self.assertEqual(smoothness.pose_steps(self.posed(300, lambda f: 3.0 * f))["held"], 0.0)
        found = smoothness.pose_steps(self.posed(840, lambda f: 3.0 * min(f, 240)))
        self.assertGreater(found["held"], 0.7)

    def test_a_turn_alone_moves_no_feet(self):
        found = smoothness.pose_steps(self.posed(120, lambda f: 20.0, lambda f: 0.1 * f))
        self.assertEqual(found["held"], 1.0)


class NarrowAmbientFilters(unittest.TestCase):
    MSTT_TYPE = next(k for k, v in FORM_TYPE_NAMES.items() if v == "MSTT")
    FURN_TYPE = next(k for k, v in FORM_TYPE_NAMES.items() if v == "FURN")
    ACTI_TYPE = next(k for k, v in FORM_TYPE_NAMES.items() if v == "ACTI")

    TREE_TYPE = next(k for k, v in FORM_TYPE_NAMES.items() if v == "TREE")

    def frozen_apart(self, ref, node, other_rotate):
        """ref, and the same reference with its bone frozen at another phase (the elder-scroll and golden-claw runs)."""
        return {**ref, "pose": {node: {**ref["pose"][node], "rotate": other_rotate}}}

    def test_a_cairn_banners_looping_bones_are_not_state_but_its_place_presence_and_flags_are(self):
        for base, node in ((0xB6336, "Banner4_Bot1_05"), (0xB6337, "Banner3_Bot1_05")):
            banner = {"id": 0x9BBB7, "base": base, "type": self.MSTT_TYPE, "cell": 0x9766, "flags": 9, "changes": 2,
                      "position": [100.0, 200.0, 300.0], "rotation": [0.0, 0.0, 1.2],
                      "pose": {node: {"position": [10.0, 20.0, 30.0], "rotate": [1.0] + [0.0] * 8}}}
            swayed = {**banner, "pose": {node: {"position": [26.0, 48.0, 65.0], "rotate": [0.0, 1.0] + [0.0] * 7}}}
            with self.subTest(node=node):
                self.assertEqual(world_differences({banner["id"]: banner}, {swayed["id"]: swayed}), {})
                self.assertIn("position", only_pair(banner, {**swayed, "position": [300.0, 200.0, 300.0]}))
                self.assertIn("flags", only_pair(banner, {**swayed, "flags": 9 | 0x800}))
                self.assertEqual(list(world_differences({banner["id"]: banner}, {}).values()), [{"present": "host only"}])

    def test_a_trees_swaying_branches_are_not_state_but_its_place_flags_and_bodies_are(self):
        body = {"node": "TreePineForest03", "in_world": True, "motion": 5, "position": [11919.0, -75655.0, 6422.0],
                "rotation": [0.0, 0.0, 0.0, 1.0]}
        tree = {
            "id": 0x5C197, "base": 0x4B016, "type": self.TREE_TYPE, "cell": 0x97EE, "flags": 0, "changes": 1,
            "position": [11919.0, -75655.0, 6422.0], "rotation": [0.0, 0.0, 0.5], "collision": [body],
            "pose": {"BranchBoneLow01": {"position": [11919.0, -75655.0, 6800.0],
                                         "rotate": [-0.83, -0.36, -0.43, 0.36, -0.93, 0.08, -0.43, -0.09, 0.90]}},
        }
        swayed = self.frozen_apart(tree, "BranchBoneLow01", [-0.85, -0.38, -0.37, 0.36, -0.92, 0.12, -0.39, -0.04, 0.92])
        self.assertEqual(world_differences({tree["id"]: tree}, {swayed["id"]: swayed}), {})
        moved = {**swayed, "position": [12119.0, -75655.0, 6422.0]}
        self.assertIn("position", only_pair(tree, moved))
        disabled = {**swayed, "flags": 0x800}
        self.assertIn("flags", only_pair(tree, disabled))
        fallen = {**swayed, "collision": [{**body, "in_world": False}]}
        self.assertIn("collision", only_pair(tree, fallen))

    def test_sawmill_log_body_place_is_ignored_while_in_world_and_other_bodies_stay_checked(self):
        log_body = {"node": "MillLogLeft", "in_world": True, "motion": 4, "position": [19912.0, -43834.0, 119.0], "rotation": [0.0, 0.0, 0.0, 1.0]}
        other_body = {"node": "MillWheel", "in_world": True, "motion": 4, "position": [100.0, 200.0, 300.0], "rotation": [0.0, 0.0, 0.0, 1.0]}
        sawmill = {"id": 0x71DFC, "base": 0x71C47, "type": self.FURN_TYPE, "cell": 0x9732, "flags": 0, "position": [0.0, 0.0, 0.0],
                   "collision": [log_body, other_body]}
        shifted = {**sawmill, "collision": [{**log_body, "position": [20096.0, -43625.0, 120.0]}, other_body]}
        self.assertEqual(world_differences({sawmill["id"]: sawmill}, {shifted["id"]: shifted}), {})
        missing_in_world = {**sawmill, "collision": [{**log_body, "in_world": False}, other_body]}
        self.assertIn("collision", only_pair(sawmill, missing_in_world))
        moved_wheel = {**sawmill, "collision": [log_body, {**other_body, "position": [150.0, 200.0, 300.0]}]}
        self.assertIn("collision", only_pair(sawmill, moved_wheel))

    def test_each_moving_part_of_the_mill_cut_is_a_lag_apart(self):
        # MillLogRight 5.7 and SawSash 21 units apart mid-cut.
        parts = [{"node": node, "in_world": True, "motion": 4, "position": [19851.0, -43894.0, 119.0],
                  "rotation": [0.0, 0.0, 0.0, 1.0]} for node in ("MillLogRight", "SawSash")]
        sawmill = {"id": 0x71DFC, "base": 0x71C47, "type": self.FURN_TYPE, "cell": 0x9732, "flags": 0,
                   "position": [0.0, 0.0, 0.0], "collision": parts}
        cut = {**sawmill, "collision": [{**body, "position": [19847.0, -43899.0, 98.0]} for body in parts]}
        self.assertEqual(world_differences({sawmill["id"]: sawmill}, {cut["id"]: cut}), {})

    def test_cover_plate_pose_is_still_reported(self):
        plate = {
            "id": 0x402A89C, "base": 0x1BA5A, "type": self.ACTI_TYPE, "cell": 0x123, "flags": 0, "changes": 2,
            "position": [0.0, 0.0, 0.0],
            "pose": {"CoverPlate01": {"position": [0.0, 0.0, 0.0], "rotate": [1.0] + [0.0] * 8}},
        }
        turned = {**plate, "pose": {"CoverPlate01": {"position": [0.0, 0.0, 0.0], "rotate": [0.0, 1.0] + [0.0] * 7}}}
        self.assertIn("pose", only_pair(plate, turned))

class CellCornerActivators(unittest.TestCase):
    """Each game makes one activator at every loaded cell's corner, all on one base it creates itself: the two games'
    ids differ (Riverwood: host base FF000834, guest FF00095F)."""

    @staticmethod
    def corner(ref_id, base, cell, x, y):
        return {ref_id: dict(id=ref_id, base=base, type=24, cell=cell, flags=0x4008, position=[x, y, -250.0],
                             rotation=[0.0, 0.0, 0.0], scale=1.0, has_3d=True, hidden=False)}

    def worlds(self, guest_cells):
        host, guest = {}, {}
        for n, (cell, x, y) in enumerate([(38739, 10240, -51200), (38708, 10240, -47104), (38644, 18432, -38912)]):
            host |= self.corner(0xFF000829 + n, 0xFF000834, cell, x, y)
        for n, (cell, x, y) in enumerate(guest_cells):
            guest |= self.corner(0xFF000959 + n, 0xFF00095F, cell, x, y)
        return host, guest

    def test_each_game_s_own_base_pairs_by_type_cell_and_place(self):
        host, guest = self.worlds([(38739, 10240, -51200), (38708, 10240, -47104), (38644, 18432, -38912)])
        self.assertEqual(world_differences(host, guest), {})

    def test_a_missing_or_moved_one_still_fails(self):
        host, guest = self.worlds([(38739, 10240, -51200), (38708, 10240, -47104)])
        self.assertEqual([d["present"] for d in world_differences(host, guest).values()], ["host only"])
        host, guest = self.worlds([(38739, 10240, -51200), (38708, 10240, -47104), (38644, 18432, -38812)])
        self.assertEqual(sorted(d["present"] for d in world_differences(host, guest).values()),
                         ["client only", "host only"])
        host, guest = self.worlds([(38739, 10240, -51200), (38708, 10240, -47104), (38645, 18432, -38912)])
        self.assertEqual(len(world_differences(host, guest)), 2)

    def test_a_base_from_the_master_file_still_pairs_by_base(self):
        host, guest = self.corner(0xFF000900, 0x1234, 38739, 0, 0), self.corner(0xFF000A00, 0x1235, 38739, 0, 0)
        self.assertEqual(len(world_differences(host, guest)), 2)

    def test_two_player_made_weapons_at_one_place_still_differ(self):
        weapon = lambda ref_id, base: {ref_id: dict(id=ref_id, base=base, type=41, cell=38739, flags=0,
                                                  position=[0.0, 0.0, 0.0], rotation=[0.0, 0.0, 0.0], scale=1.0,
                                                  has_3d=True, hidden=False)}
        self.assertEqual(FORM_TYPE_NAMES[41], "WEAP")
        self.assertEqual(len(world_differences(weapon(0xFF000900, 0xFF000901), weapon(0xFF000A00, 0xFF000A01))), 2)

    def test_an_id_read_twice_keeps_both_rows(self):
        a = dict(id=0xFF0008DD, base=0xFF0008DD, type=24)
        b = dict(id=0xFF0008DD, base=0xFF000834, type=24)
        refs = {a["id"]: a, CreatedKey(b): b}
        self.assertEqual(len(refs), 2)
        self.assertTrue(all(key >= 0xFF000000 for key in refs))


class HeadTrackComparisonTests(unittest.TestCase):
    """ai_state.head_track: compared only where the engine reads the slots (compare_field)."""

    @staticmethod
    def differs(owner, copy):
        from coop_harness.comparisons import compare_field
        return compare_field("ai_state.head_track", owner, copy, {"player": False, "identity": {}})

    def test_unread_on_either_game_is_no_difference(self):
        # Skyrim: a killed wolf's copy holds each game's own player in slot 0; the engine reads neither.
        self.assertIsNone(self.differs("unread", ["session 2"]))
        self.assertIsNone(self.differs(["session 1"], "unread"))
        self.assertIsNone(self.differs("unread", "unread"))

    def test_read_on_both_compares_the_target(self):
        self.assertEqual(self.differs(["session 1"], ["session 2"]), "differs")
        self.assertEqual(self.differs([], ["session 2"]), "differs")
        self.assertIsNone(self.differs(["session 1"], ["session 1"]))

    def test_alternation_is_each_games_own(self):
        # Slot 2 alone on the game whose player is spoken to, slots 2 and 0 on the other.
        self.assertIsNone(self.differs(["session 1"], ["session 1", "session 2"]))
        # Ralof in Helgen's scene: the owner looked at its slot 0 under slot 2, and its copy showed that.
        self.assertIsNone(self.differs(["session 1", "session 2"], ["session 2"]))
        self.assertEqual(self.differs(["session 3"], ["session 1", "session 2"]), "differs")
        self.assertEqual(self.differs(["session 1", "session 3"], ["session 1", "session 2"]), "differs")

    def test_one_side_unread_is_named(self):
        from coop_harness.comparisons import head_track_one_sided
        actor = lambda role, shut: {"role": role, "mod": {"session_id": 1}, "ai": {"head_track_shut": shut}, "player": False, "identity": {}}
        lines = head_track_one_sided({"host": {"7": actor("own", None)}, "client": {"8": actor("copy", "out of range")}})
        self.assertEqual(len(lines), 1)
        self.assertIn("unread on client (out of range)", lines[0])
        self.assertEqual(head_track_one_sided({"host": {"7": actor("own", "knocked")}, "client": {"8": actor("copy", "race")}}), [])
        # Session -1: a held copy and an unlinked own actor are no pair.
        unlinked = lambda role, shut: {**actor(role, shut), "mod": {"session_id": -1}}
        self.assertEqual(head_track_one_sided({"host": {"7": unlinked("own", None)}, "client": {"8": unlinked("copy", "race")}}), [])


class UndrawnBodies(unittest.TestCase):
    """A copy's skeleton is its last drawn pose while its 3D is culled: nobody sees it."""

    LYING = {"player": True, "pose": {"floor_gap": 0.0, "pelvis": 9.0, "head": 16.0}, "state": {}, "placement": {}}

    def test_a_drawn_body_lying_while_it_should_stand_is_a_problem(self):
        from coop_harness.comparisons import body_problems
        self.assertEqual(len(body_problems(self.LYING)), 1)

    def test_an_undrawn_bodys_skeleton_is_not_judged_but_its_feet_are(self):
        from coop_harness.comparisons import body_problems
        self.assertEqual(body_problems(self.LYING, bones=False), [])
        sunk = dict(self.LYING, pose={"floor_gap": -30.0, "pelvis": 41.0, "head": 94.0})
        self.assertEqual(len(body_problems(sunk, bones=False)), 1)


if __name__ == "__main__":
    unittest.main()
