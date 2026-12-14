"""The v1 controls must read the chosen form again after a real menu action and each load step."""
import unittest
from pathlib import Path
from unittest.mock import call, patch

from .common import BLUE_MOUNTAIN_FLOWER, FIRE_DAMAGE_ENCHANTMENT, ITEM_LISTS, WHEAT
from .errors import Inconclusive, TestFailure
from .scenarios import v1
from .test_join_evidence import offline


class KnowledgeControls(unittest.TestCase):
    def setUp(self):
        windows = patch.object(v1, "WINDOWS", False)
        windows.start()
        self.addCleanup(windows.stop)
        self.ctx = offline()
        self.ctx.game_state.return_value = {"online": True}
        self.ctx.stop_game.return_value = True
        self.ctx.game.side_effect = {"host": self.ctx.host}.__getitem__
        self.ctx.host.read_status.return_value = dict(menus=[])
        slot = patch.object(v1.solo_save, "console_slot", return_value=Path("Control.ess"))
        slot.start()
        self.addCleanup(slot.stop)
        checkpoint = patch.object(v1.solo_save, "console_save", return_value="Control")
        self.checkpoint = checkpoint.start()
        self.addCleanup(checkpoint.stop)

    def observations(self, *rows):
        self.ctx.host.rpc.side_effect = [dict(row, ok=True) for row in rows]

    def test_shared_windows_saves_are_refused_before_the_menu_actions(self):
        with patch.object(v1, "WINDOWS", True):
            for scenario in (v1.ingredient_host_control, v1.enchantment_host_control):
                with self.assertRaisesRegex(Inconclusive, "isolated"):
                    scenario(self.ctx)
        self.ctx.player_command.assert_not_called()
        self.ctx.host.rpc.assert_not_called()
        self.checkpoint.assert_not_called()

    def test_eating_cannot_lose_an_additional_new_effect_on_closing_inventory(self):
        before = dict(name="Flower", effects=0)
        closed = dict(before, effects=1)
        self.observations(before, dict(before, effects=5), closed)
        with self.assertRaisesRegex(TestFailure, "closing Inventory") as failure:
            v1.ingredient_host_control(self.ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.checkpoint.assert_not_called()
        self.ctx.launch.assert_not_called()

    def test_inventory_uses_the_first_unknown_effect_and_the_native_name(self):
        ctx = self.ctx
        before = dict(name="Wheat", effects=4, uses=1)
        learned = dict(before, effects=5, uses=2)
        self.observations(dict(effects=1), before, learned, learned, learned, learned)
        v1.ingredient_host_control(ctx)
        read = call.host.rpc({"cmd": "knowledge", "form": WHEAT})
        self.assertEqual([c for c in ctx.method_calls if c[0] in ("host.rpc", "player_command")], [
            call.host.rpc({"cmd": "knowledge", "form": BLUE_MOUNTAIN_FLOWER}), read,
            call.player_command("host", {"cmd": "give_item", "item": WHEAT, "count": 1}), read, read, read, read])
        ctx.open_inventory.assert_called_once_with("host", "$Ingredients")
        ctx.select_entry.assert_called_once_with("host", "InventoryMenu", ITEM_LISTS + ".ItemsList", before["name"])
        self.assertEqual(ctx.launch.call_args.args[0].save, "Control")
        self.assertEqual([name for name, _, _ in ctx.method_calls if name != "game"][-4:],
                         ["host.rpc", "start_session", "joins_with_world", "host.rpc"])

    def test_a_discovery_lost_at_menu_close_cannot_pass_as_an_empty_mask(self):
        ctx = self.ctx
        before = dict(name="Flower", effects=0, uses=0)
        self.observations(before, dict(before, effects=1), before)
        with self.assertRaisesRegex(TestFailure, "closing Inventory") as failure:
            v1.ingredient_host_control(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.checkpoint.assert_not_called()

    def test_rejoining_cannot_hide_a_lost_ingredient_effect_on_load(self):
        self.observations(dict(effects=1), dict(effects=5))
        with patch.object(v1, "learn_ingredient", return_value=(WHEAT, 5)):
            with self.assertRaisesRegex(TestFailure, "on load") as failure:
                v1.ingredient_host_control(self.ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)

    def test_the_same_base_without_its_learned_flag_fails_on_load(self):
        self.observations(dict(form=42, known=False), dict(form=42, known=True))
        with patch.object(v1, "learn_enchantment", return_value=(FIRE_DAMAGE_ENCHANTMENT, 42)):
            with self.assertRaisesRegex(TestFailure, "on load") as failure:
                v1.enchantment_host_control(self.ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)

    def test_a_failed_shutdown_cannot_launch_another_host(self):
        self.ctx.stop_game.return_value = False
        with self.assertRaisesRegex(Inconclusive, "stop the host"):
            v1.reload_host_save(self.ctx, WHEAT, "Control")
        self.ctx.launch.assert_not_called()

    def test_disenchanting_cannot_lose_a_learned_base_on_menu_close(self):
        self.disenchant(dict(form=42, known=False))
        with self.assertRaisesRegex(TestFailure, "closing the enchanter") as failure:
            v1.enchantment_host_control(self.ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.checkpoint.assert_not_called()

    def disenchant(self, closed, *later):
        ctx = self.ctx
        ctx.host.read_status.side_effect = [
            dict(menus=["Crafting Menu"]), dict(menus=["MessageBoxMenu"]),
            dict(menus=["MessageBoxMenu"]), dict(menus=[]), dict(menus=[])]
        ctx.menu_var.side_effect = [1, 2, "You learned Fire Damage"]
        ctx.sit_state.return_value = 0
        learned = dict(form=42, known=True)
        self.observations(dict(learned, known=False), learned, closed, *later)

    def test_disenchanting_requires_the_same_learned_base_after_rejoin(self):
        ctx = self.ctx
        learned = dict(form=42, known=True)
        self.disenchant(learned, learned, dict(learned, form=43))
        with self.assertRaisesRegex(TestFailure, "after rejoin") as failure:
            v1.enchantment_host_control(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        read = call({"cmd": "knowledge", "form": FIRE_DAMAGE_ENCHANTMENT})
        self.assertEqual(ctx.host.rpc.call_args_list[-3:], [read] * 3)
        self.assertEqual(ctx.presses_box_button.call_args_list, [call("host", 0)] * 2)
