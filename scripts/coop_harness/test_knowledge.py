"""The v1 controls must read the chosen form again after a real menu action and each load step."""
import unittest
from pathlib import Path
from unittest.mock import call, patch

from .common import FIRE_DAMAGE_ENCHANTMENT, ITEM_LISTS, WHEAT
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
        with patch.object(v1, "WINDOWS", True), self.assertRaisesRegex(Inconclusive, "isolated"):
            v1.host_knowledge_after_restart(self.ctx)
        self.ctx.player_command.assert_not_called()
        self.ctx.host.rpc.assert_not_called()
        self.checkpoint.assert_not_called()

    def test_already_known_fire_damage_stops_before_either_menu(self):
        self.observations(dict(form=42, known=True))
        with self.assertRaisesRegex(Inconclusive, "unknown Fire Damage"):
            v1.host_knowledge_after_restart(self.ctx)
        self.ctx.player_command.assert_not_called()
        self.checkpoint.assert_not_called()

    def test_eating_cannot_lose_an_additional_new_effect_on_closing_inventory(self):
        before = dict(name="Flower", effects=0)
        self.observations(dict(form=42, known=False), before, dict(before, effects=5), dict(before, effects=1))
        with self.assertRaisesRegex(TestFailure, "closing Inventory") as failure:
            v1.host_knowledge_after_restart(self.ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.checkpoint.assert_not_called()
        self.ctx.launch.assert_not_called()

    def test_both_menus_then_one_restart_and_two_readings_of_each_chosen_form(self):
        ctx = self.ctx
        before = dict(name="Wheat", effects=4, uses=1)
        learned = dict(before, effects=5, uses=2)
        fire = dict(form=42, known=True)
        self.observations(dict(fire, known=False), dict(effects=1), before, learned, learned,
                          fire, fire, learned, fire, learned, fire)
        ctx.host.read_status.side_effect = [
            dict(menus=[]), dict(menus=["Crafting Menu"]), dict(menus=["MessageBoxMenu"]),
            dict(menus=["MessageBoxMenu"]), dict(menus=[]), dict(menus=[])]
        ctx.menu_var.side_effect = [1, 2, "You learned Fire Damage"]
        ctx.sit_state.return_value = 0
        v1.host_knowledge_after_restart(ctx)
        ctx.open_inventory.assert_called_once_with("host", "$Ingredients")
        ctx.select_entry.assert_any_call("host", "InventoryMenu", ITEM_LISTS + ".ItemsList", "Wheat")
        self.assertEqual([c.args[-1] for c in ctx.select_entry.call_args_list[1:]], ["$Disenchant", "V1 Fire Sword"])
        self.assertEqual(ctx.presses_box_button.call_args_list, [call("host", 0)] * 2)
        self.checkpoint.assert_called_once()
        ctx.disconnect_client.assert_called_once()
        ctx.stop_game.assert_called_once_with(_game=ctx.host)
        ctx.launch.assert_called_once()
        self.assertEqual(ctx.launch.call_args.args[0].save, "Control")
        steps = [c.args[0]["form"] if c[0] == "host.rpc" else c[0] for c in ctx.method_calls if c[0] != "game"]
        self.assertEqual(steps[steps.index("launch") + 1:], [
            WHEAT, FIRE_DAMAGE_ENCHANTMENT, "start_session", "joins_with_world", WHEAT, FIRE_DAMAGE_ENCHANTMENT])

    def test_a_gap_after_restart_cannot_hide_either_loss_or_prevent_rejoining(self):
        ctx = self.ctx
        known = dict(ok=True, form=42, known=True)
        ctx.host.rpc.side_effect = [dict(known, known=False), dict(ok=True, effects=1), None,
                                    dict(ok=True, effects=5), dict(known, form=43)]
        with (patch.object(v1, "learn_ingredient", return_value=(WHEAT, 5)), patch.object(v1, "learn_enchantment"),
              self.assertRaisesRegex(TestFailure, "on load.*effects.*after rejoin.*Fire Damage.*no reply") as failure):
            v1.host_knowledge_after_restart(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        ctx.joins_with_world.assert_called_once()
        self.assertEqual(ctx.samples[-1]["row"]["after rejoin"]["enchantment"]["form"], 43)

    def test_a_failed_shutdown_cannot_launch_another_host(self):
        self.ctx.stop_game.return_value = False
        with self.assertRaisesRegex(Inconclusive, "stop the host"):
            v1.reload_host_save(self.ctx, WHEAT, "Control")
        self.ctx.launch.assert_not_called()

    def test_disenchanting_cannot_lose_a_learned_base_on_menu_close(self):
        self.observations(dict(form=42, known=False), dict(form=42, known=True), dict(form=42, known=False))
        with (patch.object(v1, "learn_ingredient", return_value=(WHEAT, 5)),
              patch.object(v1, "disenchant_sword"), patch.object(v1, "leave_enchanter"),
              self.assertRaisesRegex(TestFailure, "closing the enchanter") as failure):
            v1.host_knowledge_after_restart(self.ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.checkpoint.assert_not_called()
