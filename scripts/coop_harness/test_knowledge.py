"""Each discovery is read again after its real menu action, the restart and the guest's return."""
import unittest
from pathlib import Path
from unittest.mock import call, patch

from .actions import knowledge
from .checks import Missing, knowledge as rules
from .common import ITEM_LISTS, WHEAT
from .errors import Inconclusive, TestFailure
from .scenarios.items import host_enchantment_knowledge_control as scenario
from .test_join_evidence import offline

FIRE = 42


class Mind:
    """What one player knows. `lost` names a step of the host that forgets a discovery."""
    def __init__(self, effects=0, known=False):
        self.effects = {form: 1 for form in knowledge.INGREDIENTS}
        self.effects[WHEAT] = effects
        self.known = known
        self.reply = lambda row: row

    def rpc(self, request):
        assert request["cmd"] == "knowledge"
        if request["form"] in self.effects:
            return self.reply(dict(ok=True, name="Wheat", effects=self.effects[request["form"]], uses=0))
        return self.reply(dict(ok=True, form=FIRE, known=self.known))


class HostDiscoveries(unittest.TestCase):
    def setUp(self):
        patches = (patch.object(knowledge, "WINDOWS", False),
                   patch.object(knowledge.solo_save, "console_slot", return_value=Path("Control.ess")),
                   patch.object(knowledge.solo_save, "console_save", return_value="Control"))
        _, _, self.checkpoint = (p.start() for p in patches)
        for p in patches:
            self.addCleanup(p.stop)
        ctx = self.ctx = offline()
        self.host, self.guest = Mind(effects=4), Mind(effects=2)
        self.menus = []
        for game, mind in ((ctx.host, self.host), (ctx.guest, self.guest)):
            game.rpc.side_effect = mind.rpc
            game.read_status.side_effect = lambda **_: dict(menus=list(self.menus))
        ctx.game.side_effect = {"host": ctx.host, "client": ctx.guest}.__getitem__
        ctx.game_state.return_value = dict(online=True)
        ctx.stop_game.return_value = True
        ctx.sit_state.return_value = 0
        ctx.menus.side_effect = lambda game: set(self.menus)
        ctx.open_inventory.side_effect = lambda game, page: self.menus.append("InventoryMenu")
        ctx.activate_on.side_effect = lambda game, ref: self.menus.append("Crafting Menu")
        ctx.tap_key.side_effect = self.tap
        ctx.menu_var.side_effect = lambda game, menu, path: (
            "You learned Fire Damage" if menu == "MessageBoxMenu" else next(self.pages))
        ctx.presses_box_button.side_effect = self.answer
        self.pages = iter((1, 2))
        self.learned = 1

    def tap(self, game, key):
        if key == knowledge.TAB_KEY:
            self.menus.pop()
        elif key == knowledge.ACTIVATE_KEY and self.menus == ["InventoryMenu"]:
            self.host.effects[WHEAT] |= self.learned
        elif key == knowledge.ACTIVATE_KEY:
            self.menus.append("MessageBoxMenu")

    def answer(self, game, button):
        if self.host.known:  # The notice after the confirmation.
            self.menus.remove("MessageBoxMenu")
        self.host.known = True

    def forget(self, step, mind, **facts):
        """The player loses the fact as the step runs."""
        def happen(*_, **__):
            for name, value in facts.items():
                if name == "effects":
                    mind.effects[WHEAT] = value
                else:
                    setattr(mind, name, value)
        getattr(self.ctx, step).side_effect = happen

    def test_both_discoveries_survive_one_restart_and_the_guest_learns_neither(self):
        ctx = self.ctx
        scenario.run(ctx)
        ctx.player_command.assert_any_call("host", dict(cmd="give_item", item=WHEAT, count=1))
        ctx.open_inventory.assert_called_once_with("host", "$Ingredients")
        self.assertEqual([c.args[-2:] for c in ctx.select_entry.call_args_list],
                         [(ITEM_LISTS + ".ItemsList", "Wheat"), (knowledge.LISTS + ".CategoriesList", "$Disenchant"),
                          (knowledge.LISTS + ".ItemsList", knowledge.SWORD_NAME)])
        self.assertEqual(ctx.presses_box_button.call_args_list, [call("host", 0)] * 2)
        self.checkpoint.assert_called_once()
        self.assertEqual(ctx.launch.call_args.args[0].save, "Control")
        steps = [c[0] for c in ctx.method_calls if c[0] in (
            "disconnect_client", "stop_game", "launch", "host.rpc", "guest.rpc", "start_session", "joins_with_world")]
        self.assertEqual(steps[steps.index("disconnect_client"):], [
            "disconnect_client", "stop_game", "launch", "host.rpc", "host.rpc", "start_session", "joins_with_world",
            "host.rpc", "host.rpc", "guest.rpc", "guest.rpc"])
        # The effect known before and the one eating taught both have to last.
        self.assertIn("effects 0x5", ctx.samples[-2]["description"])

    def test_each_later_step_can_lose_a_discovery(self):
        for step, facts, why in (("launch", dict(effects=4), "effects 0x5 .*in the restarted game: expected ingredient"),
                                 ("launch", dict(known=False), "in the restarted game: Fire Damage"),
                                 ("joins_with_world", dict(effects=1), "after the guest rejoins: expected ingredient"),
                                 ("joins_with_world", dict(known=False), "after the guest rejoins: Fire Damage")):
            self.setUp()
            self.forget(step, self.host, **facts)
            with self.subTest(step=step, facts=facts), self.assertRaisesRegex(TestFailure, why) as failure:
                scenario.run(self.ctx)
            self.assertIs(type(failure.exception), TestFailure)

    def test_closing_a_menu_cannot_lose_what_it_taught(self):
        def stand(*_):
            self.host.effects[WHEAT] = 4
            return 0

        self.ctx.sit_state.side_effect = stand
        with self.assertRaisesRegex(TestFailure, "after closing both menus"):
            scenario.run(self.ctx)
        self.checkpoint.assert_not_called()

    def test_the_guest_must_not_find_the_hosts_discoveries(self):
        for step, facts, why in (("sit_state", dict(known=True), "by the host's discoveries.*known was True"),
                                 ("joins_with_world", dict(effects=3), "after it rejoins.*effects was 3")):
            self.setUp()
            self.forget(step, self.guest, **facts)
            if step == "sit_state":
                forget = self.ctx.sit_state.side_effect
                self.ctx.sit_state.side_effect = lambda *_: forget() or 0
            with self.subTest(step=step), self.assertRaisesRegex(TestFailure, why):
                scenario.run(self.ctx)

    def test_an_unreadable_player_or_known_discovery_stops_before_either_menu(self):
        def unready(mind, **facts):
            for name, value in facts.items():
                setattr(mind, name, value)

        for mind, facts, why in ((self.host, dict(known=True), "Fire Damage yet"),
                                 (self.host, dict(effects=dict.fromkeys(knowledge.INGREDIENTS, 1)), "unknown first effect"),
                                 (self.host, dict(reply=lambda row: dict(row, name="") if "name" in row else row), "selectable"),
                                 (self.guest, dict(reply=lambda row: None), "what the guest knows")):
            before = dict(vars(mind))
            unready(mind, **facts)
            with self.subTest(why=why), self.assertRaisesRegex(Inconclusive, why):
                scenario.run(self.ctx)
            unready(mind, **before)
            self.ctx.player_command.assert_not_called()
        self.checkpoint.assert_not_called()

    def test_shared_windows_saves_are_refused_first(self):
        with patch.object(knowledge, "WINDOWS", True), self.assertRaisesRegex(Inconclusive, "isolated"):
            scenario.run(self.ctx)
        self.ctx.host.rpc.assert_not_called()

    def test_a_failed_shutdown_cannot_launch_another_host(self):
        self.ctx.stop_game.return_value = False
        with self.assertRaisesRegex(Inconclusive, "stop the host"):
            scenario.run(self.ctx)
        self.ctx.launch.assert_not_called()

    def test_a_failure_in_the_inventory_closes_it(self):
        self.learned = 0
        with self.assertRaisesRegex(TestFailure, "eating teaches"):
            scenario.run(self.ctx)
        self.assertEqual(self.menus, [])


class Rules(unittest.TestCase):
    def test_a_gap_cannot_hide_the_loss_of_the_other_discovery(self):
        good = dict(ingredient=dict(effects=5), enchantment=dict(known=True, form=FIRE))
        self.assertEqual(rules.both(good, 5, FIRE), [])
        self.assertEqual(len(rules.both(dict(good, ingredient=dict(gap="no reply"),
                                             enchantment=dict(known=False, form=FIRE)), 5, FIRE)), 2)
        self.assertTrue(rules.both(dict(good, enchantment=dict(known=True, form=43)), 5, FIRE))
        for lost in (dict(good, ingredient=dict(gap="no reply")), dict(good, enchantment=dict(form=FIRE)),
                     dict(good, ingredient=dict(effects=True)), dict(good, ingredient=dict(effects=16))):
            with self.subTest(lost=lost), self.assertRaises(Missing):
                rules.both(lost, 5, FIRE)

    def test_the_guest_baseline_needs_both_readings(self):
        good = dict(ingredient=dict(effects=0), enchantment=dict(known=False, form=FIRE))
        self.assertEqual(rules.readable(good) + rules.unchanged(good, good), [])
        self.assertTrue(rules.unchanged(dict(good, ingredient=dict(effects=1)), good))
        with self.assertRaises(Missing):
            rules.readable(dict(good, enchantment=dict(gap="no reply")))

    def test_confirmation_alone_is_not_the_learned_enchantment_notice(self):
        self.assertTrue(rules.notice(dict(menus=["MessageBoxMenu"], text="Confirm?")))
        self.assertEqual(rules.notice(dict(menus=["MessageBoxMenu"], text="You learned Fire Damage")), [])
        with self.assertRaises(Missing):
            rules.notice(dict(menus=["MessageBoxMenu"], text=None))
