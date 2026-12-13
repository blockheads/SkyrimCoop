"""Check the observations used by the native scenarios with scripted replies."""
import unittest
from unittest.mock import Mock, call, patch

from .actions.play_verbs import PlayerVerbs
from .actions.repro import ReproActions, _line
from .common import ACTIVATE_KEY, ESCAPE_KEY, MENU_RIGHT_KEY, TAB_KEY
from .errors import TestFailure as Failure
from .registrations import register_flows
from .registry import Registry
from .scenarios import party_conditions, party_save


def wait(label, observe, timeout, *, explain=None):
    for _ in range(3):
        if result := observe():
            return result
    raise Failure(f"{label} after {timeout}s: {explain() if explain else ''}")


class LiveOracles(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=Failure, wait_for=wait)

    def test_party_save_starts_with_the_full_native_refusal_report(self):
        reasons = ("guest_save", "guest_load", "unsettled", "busy", "native_failure", "record_failure",
                   "missing_record", "cleaning_up", "question", "interrupted")
        counts = {who: {reason: dict(total=0, autosaves=0) for reason in reasons} for who in ("host", "guest")}
        self.ctx.player_command.side_effect = lambda who, request: {"session": {"save_refusals": counts[who]}}
        with patch.object(party_save, "log"):
            party_save.refusals(self.ctx, 0)
            counts["host"]["cleaning_up"]["total"] = 1
            with self.assertRaisesRegex(Failure, "host.*cleaning_up"):
                party_save.refusals(self.ctx, 0)
            counts["host"]["cleaning_up"]["total"] = 0
            for total in (1, 2):
                counts["guest"]["guest_save"]["total"] = total
                party_save.refusals(self.ctx, total)
            counts["guest"]["guest_save"]["autosaves"] = 1
            with self.assertRaisesRegex(Failure, "guest.*autosaves"):
                party_save.refusals(self.ctx, 2)

    def test_package_checks_guest_only_neither_then_host_only_in_range(self):
        registry = Registry()
        register_flows(registry)
        flow = registry["party-conditions"]
        self.assertEqual(flow.fixture, "loaded")
        subject = {"actors": [{"form": 41, "position": [100, 0, 0]}]}
        near = dict(ready=True, host=1100, guests=[dict(distance=200)], near=True, far=False)
        far = dict(near, guests=[dict(distance=1250)], near=False, far=True)
        host_near = dict(far, host=100, near=True, far=False)
        self.ctx.player_command.side_effect = [
            subject, dict(ready=False), near,
            subject, dict(far, far=None), far,
            subject, dict(near, host=100), dict(far, host=100), host_near]
        with (patch.object(party_conditions.population, "fresh") as fresh,
              patch.object(party_conditions.pickup, "connect"),
              patch.object(party_conditions.native_followers, "spawn", return_value={"host": 41}),
              patch.object(party_conditions, "log")):
            flow.run(self.ctx)
        fresh.assert_called_once_with(self.ctx, "Riverwood")
        self.assertEqual(self.ctx.console_on.call_args_list, [
            call("host", "player.setpos x 1200"), call("guest", "player.setpos x 1350"),
            call("host", "player.setpos x 200")])
        self.assertEqual(self.ctx.player_command.call_args_list.count(
            call("host", {"cmd": "package_condition", "actor": 41})), 7)

    def test_golden_claw_waits_for_the_guest_using_native_quest_reads(self):
        self.ctx.quest_stage.side_effect = [40, 30, 40, 40]
        result = ReproActions.expect(self.ctx, "39645", "stage", value=[40], seconds=10)
        self.assertEqual(result, {"stages": {"host": 40, "guest": 40}})
        self.assertEqual(self.ctx.quest_stage.call_args_list, [call("", 0x39645), call("client", 0x39645)] * 2)
        self.ctx.console_on.assert_not_called()

    def test_both_games_must_be_at_the_stage_in_the_same_poll(self):
        self.ctx.quest_stage.side_effect = [40, 30, 50, 40, 50, 40]
        with self.assertRaisesRegex(Failure, "10s.*host.*50.*guest.*40"):
            ReproActions.expect(self.ctx, "39645", "stage", value=[40], seconds=10)

    def test_editor_id_without_a_wait_still_checks_both_games_immediately(self):
        self.ctx.console_on.side_effect = [[">> 10.00"], [">> 0.00"]]
        with self.assertRaisesRegex(Failure, "FreeformRiverwood01.*guest.*0"):
            ReproActions.expect(self.ctx, "FreeformRiverwood01", "stage", value=[10])
        self.ctx.quest_stage.assert_not_called()

    def test_menu_taps_once_and_checks_the_native_stack_even_for_zero_flags(self):
        closed, opened = dict(ok=True, flags=None), dict(ok=True, flags=0)
        self.ctx.menu_flags.side_effect = [closed, closed, opened, opened, opened, closed]
        self.assertEqual(PlayerVerbs.menu(self.ctx, "", "Journal Menu"), opened)
        self.assertEqual(PlayerVerbs.menu(self.ctx, "", "Journal Menu"), opened)
        self.assertEqual(PlayerVerbs.menu(self.ctx, "", "Journal Menu", False), closed)
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("", ESCAPE_KEY), call("", TAB_KEY)])
        self.ctx.player_command.assert_not_called()

    def test_inventory_uses_the_character_menu_without_selecting_an_item(self):
        self.ctx.open_inventory.side_effect = lambda game, category: PlayerVerbs.open_inventory(self.ctx, game, category)
        self.ctx.menus.side_effect = [{"TweenMenu"}, {"InventoryMenu"}]
        self.ctx.menu_flags.side_effect = [dict(flags=None), dict(flags=1)]
        PlayerVerbs.menu(self.ctx, "client", "InventoryMenu")
        self.assertEqual(self.ctx.tap_key.call_args_list, [
            call("client", TAB_KEY), call("client", MENU_RIGHT_KEY), call("client", ACTIVATE_KEY)])
        self.ctx.select_entry.assert_not_called()

    def test_recorded_container_close_uses_input_and_open_requires_a_target(self):
        request = {"cmd": "menu", "name": "ContainerMenu", "show": False}
        self.assertEqual(_line("harness", {"game": "guest", "request": request}),
                         "ctx.menu('client', 'ContainerMenu', False)")
        self.ctx.menu_flags.return_value = dict(flags=None)
        with self.assertRaisesRegex(Failure, "interacting"):
            PlayerVerbs.menu(self.ctx, "client", "ContainerMenu")
        self.ctx.tap_key.assert_not_called()
        self.ctx.menu_flags.return_value = dict(flags=0)
        with self.assertRaisesRegex(Failure, "ContainerMenu closes"):
            PlayerVerbs.menu(self.ctx, "client", "ContainerMenu", False)
        self.ctx.tap_key.assert_called_once_with("client", TAB_KEY)
