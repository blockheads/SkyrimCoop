"""The shared chest scenario against two small games, and each way its evidence can be wrong or missing."""
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions import chest as actions
from .actions.inventory import InventoryActions
from .checks import Missing, chest
from .common import DOOR_CLOSED, DOOR_CLOSING, ITEM_LISTS, SMALL_CHEST, SWEETROLL, TAB_KEY, TAKE_ALL_KEY
from .errors import GameCrash, Inconclusive, TestFailure as Failure
from .scenarios.items import native_chest
from .actions.menus import ITEM_NAMES
from .offline import polls

MENU = actions.MENU


class Game:
    def __init__(self, duo, name, rolls):
        self.duo, self.name, self.rolls = duo, name, rolls
        self.held, self.listed, self.open, self.stamina = 0, 0, False, 100

    def rpc(self, request):
        assert request == {"cmd": "holder_status", "object": SMALL_CHEST, "item": SWEETROLL}
        return dict(ok=True, held=self.held, expected=self.rolls, carried=None if self.open else self.rolls)

    def read_status(self, live=False):
        self.duo.hour += 0.1
        self.stamina += 10
        return dict(menus=[MENU] if self.open else [], world={"20": dict(values=dict(stamina=self.stamina))},
                    game=dict(time=dict(hour=self.duo.hour % 24, raw_days=int(self.duo.hour // 24))))


class Duo:
    """The host's chest is the real one. A guest's refreshes only while its menu is open."""

    def __init__(self, save):
        self.save = save
        self.hour = 12.0
        self.host, self.guest = Game(self, "host", 4), Game(self, "guest", 1)
        self.games = dict(host=self.host, guest=self.guest)
        self.ctx = ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.game.side_effect = lambda who: self.games[who or "host"]
        ctx.menus.side_effect = lambda who, **_: {MENU} if self.games[who].open else set()
        ctx.takes_input.side_effect = lambda who: not self.games[who].open
        ctx.world_state.return_value = {SMALL_CHEST: {"open_state": DOOR_CLOSED}}
        ctx.activate_on.side_effect = self.activate
        ctx.console_on.side_effect = self.console
        ctx.item_count.side_effect = lambda who, holder, item: (
            self.games[who].rolls if holder == 0x14 else self.games[who].held)
        ctx.menu_var.side_effect = self.menu_var
        ctx.menu_flags.return_value = dict(flags=0, pauses=0)
        ctx.tap_key.side_effect = self.tap
        ctx.take_from_open_container.side_effect = lambda who: InventoryActions.take_from_open_container(ctx, who)
        ctx.saves_written.return_value = Mock(side_effect=[False, True])

    def activate(self, who, ref):
        self.games[who].open = True
        self.refresh()

    def refresh(self):
        for game in self.games.values():
            if game.open:
                game.held = game.listed = self.host.held

    def console(self, who, line):
        if line == f"save {self.save.stem}" and who == "host":
            self.save.write_bytes(b"TESV_SAVEGAME")
            self.save.with_suffix(".skse").write_bytes(b"SKSE")
        if line.startswith(f"{SMALL_CHEST:X}."):
            count = int(line.split()[-1])
            self.host.held += count if ".additem " in line else -count
            self.refresh()

    def menu_var(self, who, menu, path):
        game = self.games[who]
        if path == ITEM_LISTS + ".currentState":
            return 2
        if path == ITEM_NAMES + ".length":
            return int(game.rolls > 0) + int(game.listed > 0)
        return "Sweet Roll"

    def tap(self, who, key):
        game = self.games[who]
        if key == TAKE_ALL_KEY:
            game.rolls += self.host.held
            self.host.held = 0
            self.refresh()
        game.open = False


class NativeChest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.save = Path(folder.name) / "ChestTest.ess"
        self.duo = Duo(self.save)
        self.ctx = self.duo.ctx
        slot = patch.object(actions.solo_save, "console_slot", return_value=self.save)
        slot.start()
        self.addCleanup(slot.stop)
        connect = patch.object(actions, "connect")
        connect.start()
        self.addCleanup(connect.stop)

    def shared_chest(self):
        return actions.shared_chest(self.ctx)

    def test_a_readable_list_without_an_open_menu_cannot_prove_activation(self):
        self.ctx.activate_on.side_effect = None
        with self.assertRaisesRegex(Failure, "ContainerMenu open"):
            native_chest.run(self.ctx)
        self.ctx.activate_on.assert_called_once_with("guest", SMALL_CHEST)
        self.ctx.menu_var.assert_not_called()

    def test_a_blocked_approach_stops_before_pressing_activate(self):
        self.ctx.place_before.side_effect = [None, Failure("no floor")]
        with self.assertRaisesRegex(Inconclusive, "no floor"):
            native_chest.run(self.ctx)
        self.assertEqual([c.args[:2] for c in self.ctx.place_before.call_args_list],
                         [("host", SMALL_CHEST), ("guest", SMALL_CHEST)])
        self.ctx.activate_on.assert_not_called()

    def test_waits_for_the_lid_even_when_the_menu_has_already_closed(self):
        self.ctx.world_state.side_effect = [{SMALL_CHEST: {"open_state": state}}
                                            for state in (DOOR_CLOSING, DOOR_CLOSED, DOOR_CLOSED)]
        with self.shared_chest() as chest:
            native_chest.guest_takes_a_live_edit(chest)
        self.assertEqual(self.ctx.world_state.call_args_list,
                         [call(who, [SMALL_CHEST]) for who in ("host", "host", "guest")])
        self.ctx.activate_on.assert_called_once_with("guest", SMALL_CHEST)

    def test_a_stuck_lid_stops_before_the_next_activation(self):
        self.ctx.world_state.side_effect = lambda who, ids: {
            SMALL_CHEST: {"open_state": DOOR_CLOSING if who == "host" else DOOR_CLOSED}}
        with self.assertRaisesRegex(Failure, "lid"):
            native_chest.run(self.ctx)
        self.ctx.activate_on.assert_called_once_with("guest", SMALL_CHEST)

    def test_every_round_uses_each_input_once_and_leaves_no_stock(self):
        native_chest.run(self.ctx)
        self.assertFalse(self.ctx.cleanup_errors)
        self.assertEqual(self.ctx.activate_on.call_args_list, [call(who, SMALL_CHEST) for who in (
            "guest", "guest", "host", "guest", "host", "host", "guest", "guest")])
        self.assertEqual(self.ctx.tap_key.call_args_list, [
            call("guest", TAKE_ALL_KEY),
            call("guest", TAB_KEY), call("host", TAKE_ALL_KEY),
            call("host", TAKE_ALL_KEY), call("guest", TAB_KEY),
            call("guest", TAKE_ALL_KEY), call("host", TAB_KEY),
            call("guest", TAKE_ALL_KEY)])
        self.ctx.console_on.assert_any_call("host", "save ChestTest")
        self.ctx.saves_written.assert_called_once_with(self.save)
        self.assertFalse(list(self.save.parent.iterdir()))
        self.assertEqual((self.duo.host.rolls, self.duo.guest.rolls, self.duo.host.held), (8, 8, 0))
        self.assertNotIn("removeitem", str(self.ctx.console_on.call_args_list))

    def test_a_list_that_keeps_a_taken_item_fails(self):
        real = self.duo.menu_var

        def stale(who, menu, path):
            return real(who, menu, path) if path.endswith("currentState") else (
                2 if path.endswith("length") else "Sweet Roll")

        self.ctx.menu_var.side_effect = stale
        with self.assertRaisesRegex(Failure, "no longer lists Sweet Roll.*listed"):
            native_chest.run(self.ctx)

    def test_a_take_after_the_save_must_reach_the_guests_bag(self):
        take = self.duo.tap

        def lost(who, key):
            take(who, key)
            if self.ctx.saves_written.called and key == TAKE_ALL_KEY:
                self.duo.guest.rolls -= 2

        self.ctx.tap_key.side_effect = lost
        with self.assertRaisesRegex(Failure, "guest carried 6, expected 8"):
            native_chest.run(self.ctx)

    def test_a_game_paused_behind_the_menu_fails(self):
        self.ctx.menu_flags.return_value = dict(flags=1, pauses=1)
        with self.assertRaisesRegex(Failure, "still pauses"):
            native_chest.run(self.ctx)

    def test_a_players_own_roll_is_not_a_chest_entry(self):
        with self.shared_chest() as chest, chest.open("guest") as menu:
            menu.expect_not_listed(SWEETROLL)
            with self.assertRaisesRegex(Failure, "Sweet Roll listed"):
                menu.expect_listed(SWEETROLL)
            chest.add(SWEETROLL, 2)
            menu.expect_listed(SWEETROLL)
            with self.assertRaisesRegex(Failure, "Sweet Roll listed"):
                menu.expect_not_listed(SWEETROLL)

    def test_listing_needs_the_item_and_a_readable_name(self):
        self.duo.guest.rolls = 0
        with self.shared_chest() as chest, chest.open("guest") as menu:
            with self.assertRaisesRegex(Failure, "Sweet Roll listed"):
                menu.expect_listed(SWEETROLL)
            chest.add(SWEETROLL, 1)
            self.ctx.menu_var.side_effect = lambda who, menu, path: 1 if path.endswith("length") else None
            with self.assertRaises(Inconclusive):
                menu.expect_listed(SWEETROLL)

    def test_only_the_host_and_open_chests_are_counted(self):
        with self.shared_chest() as chest:
            chest.add(SWEETROLL, 2)
            chest.expect_count(SWEETROLL, 2)
            with chest.open("guest"):
                self.duo.guest.held = 0
                with self.assertRaisesRegex(Failure, "guest chest 0, expected 2"):
                    chest.expect_count(SWEETROLL, 2)

    def test_the_other_players_gain_fails_and_an_unreadable_bag_is_inconclusive(self):
        with self.shared_chest() as chest:
            bags = chest.snapshot_inventories()
            self.duo.guest.rolls += 2
            bags.expect_change(SWEETROLL, guest=2, host=0)
            self.duo.host.rolls += 2
            with self.assertRaisesRegex(Failure, "host carried 6, expected 4"):
                bags.expect_change(SWEETROLL, guest=2, host=0)
            self.ctx.game.side_effect = lambda who: Mock(rpc=Mock(return_value=dict(ok=False, error="no session")))
            with self.assertRaises(Inconclusive):
                bags.expect_change(SWEETROLL, guest=2, host=0)

    def test_stock_left_before_the_start_is_inconclusive(self):
        self.duo.host.held = 1
        with self.assertRaisesRegex(Inconclusive, "host chest 1, expected 0"), self.shared_chest():
            self.fail("the chest was not empty")

    def test_the_menu_must_not_open_on_the_other_game(self):
        with self.shared_chest() as chest:
            chest.expect_closed("host")
            self.duo.host.open = True
            with self.assertRaisesRegex(Failure, "ContainerMenu open"):
                chest.expect_closed("host")
            self.duo.host.read_status = lambda live: None
            with self.assertRaises(Inconclusive):
                chest.expect_closed("host")

    def test_a_menu_closed_during_the_save_or_a_missing_save_fails(self):
        with self.shared_chest() as chest, chest.open("guest") as menu:
            self.ctx.saves_written.return_value = lambda: False
            with self.assertRaisesRegex(Failure, "written False"):
                menu.expect_open_until_saved("save")
            self.duo.guest.open = False
            with self.assertRaisesRegex(Failure, "closed during the host's save"):
                menu.expect_open_until_saved("save")

    def test_early_close_preserves_the_failure_and_cleans_up_the_finished_save(self):
        with self.assertRaisesRegex(Failure, "closed during the host's save"), self.shared_chest() as chest:
            with chest.open("guest") as menu, actions.host_save(self.ctx) as save:
                self.duo.guest.open = False
                menu.expect_open_until_saved(save)
        self.assertFalse(list(self.save.parent.iterdir()))
        self.assertFalse(self.ctx.cleanup_errors)

    def test_a_failure_closes_the_menu_and_removes_the_stock(self):
        with self.assertRaisesRegex(Failure, "original"), self.shared_chest() as chest, chest.open("guest"):
            chest.add(SWEETROLL, 3)
            raise Failure("original")
        self.ctx.tap_key.assert_called_once_with("guest", TAB_KEY)
        self.ctx.console_on.assert_called_with("host", f"{SMALL_CHEST:X}.removeitem {SWEETROLL:X} 3")
        self.assertFalse(self.ctx.cleanup_errors)

    def test_a_crash_survives_failed_cleanup(self):
        with self.assertRaises(GameCrash), self.shared_chest() as chest, chest.open("guest"):
            self.ctx.menus.side_effect = self.ctx.item_count.side_effect = Failure("game gone")
            raise GameCrash("crash")
        self.assertEqual(len(self.ctx.cleanup_errors), 2)

    def test_take_all_presses_r_once_after_the_state_changes(self):
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.menu_var.side_effect = [None, 0, 1.0]
        ctx.takes_input.side_effect = [False, True]
        InventoryActions.take_from_open_container(ctx, "guest")
        ctx.tap_key.assert_called_once_with("guest", TAKE_ALL_KEY)
        self.assertEqual(ctx.menu_var.call_count, 3)
        self.assertEqual(ctx.takes_input.call_count, 2)


class ChestChecks(unittest.TestCase):
    def test_a_known_difference_outranks_an_unreadable_game(self):
        rows = dict(host=dict(held=0, carried=3, expected=3), guest=dict(held=None, carried=None, expected=5))
        self.assertIn("host chest 0, expected 2", chest.held(rows, 2))
        with self.assertRaisesRegex(Missing, "guest chest"):
            chest.held(rows, 0)
        with self.assertRaisesRegex(Missing, "guest carried"):
            chest.carried(rows, dict(host=3, guest=5))
        self.assertIn("guest expected 5, expected 6", chest.carried(rows, dict(host=3, guest=6)))

    def test_bags_settle_on_their_shared_record(self):
        self.assertEqual(chest.settled(dict(host=dict(expected=0, carried=0))), [])
        self.assertEqual(len(chest.settled(dict(host=dict(expected=2, carried=0)))), 1)
        for carried in (None, False):
            with self.assertRaises(Missing):
                chest.settled(dict(guest=dict(expected=0, carried=carried)))

    def test_every_item_difference_survives_json_round_trip(self):
        row = dict(host={8: 1, 9: 2}, guest={7: 1, 9: 1})
        self.assertEqual(len(chest.agreement(row)), 3)
        self.assertEqual(chest.agreement(row), chest.agreement(json.loads(json.dumps(row))))
        self.assertEqual(chest.agreement(dict(host={}, guest={})), [])
        with self.assertRaises(Missing):
            chest.agreement(dict(host={}, guest=None))
        with self.assertRaises(Missing):
            chest.agreement(dict(host={"bad": 1}, guest={}))


if __name__ == "__main__":
    unittest.main()
