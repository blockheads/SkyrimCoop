"""Offline counterexamples for native menu flags, clock, list and sale observations."""
import json
from pathlib import Path
import unittest
from contextlib import nullcontext
from unittest.mock import Mock, call, patch

from .actions.dialogue import DialogueActions
from .checks import Missing, menus as rules
from .common import ACTIVATE_KEY, DOWN_KEY, ENTER_KEY, ESCAPE_KEY, MENU_RIGHT_KEY, TAB_KEY, TYPED_KEYS
from .errors import Inconclusive, TestFailure as Failure
from .actions import belethor, inventory, locks, menus, world_map
from .offline import polls
from .scenarios.dialogue import dialogue_guest_barter_return_accepts_choice as barter_return
from .scenarios.world import (
    guest_journal_keeps_world_running as guest_journal, guest_lockpick_menu_builds_lock as guest_lockpick,
    guest_menus_close_when_target_goes as target_goes, host_book_keeps_world_running as host_menus,
    host_map_keeps_world_running as host_map,
)


def status(stamina, hour, raw_days=0):
    return {"world": {"20": {"values": {"stamina": stamina}}}, "game": {"time": {"hour": hour, "raw_days": raw_days}}}


class LiveMenu(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=polls(1), failure=Failure, cleanup_errors=[])
        self.host, self.guest = Mock(), Mock()
        self.ctx.game.side_effect = lambda game: self.guest if game in ("client", "guest") else self.host
        self.ctx.menus.return_value = {"Journal Menu"}
        self.live = dict(flags=0, pauses=0)
        self.ctx.menu_flags.return_value = self.live

    def stage_book(self, guest_books):
        book = dict(base=menus.BOOK, flags=0)
        worlds = {"host": {7: book}, "guest": {8: book}}
        self.ctx.world_state.side_effect = lambda game: dict(worlds[game])

        def console(game, line):
            if "placeatme" in line:
                worlds["host"][0xFF00083B] = book
                worlds["guest"].update(dict.fromkeys(guest_books, book))
                worlds["guest"][0xFF000DDD] = dict(base=42, flags=0)

        self.ctx.console_on.side_effect = console

    def test_each_game_removes_only_its_new_book_even_if_reading_fails(self):
        # 20261220-152829 left the guest's FF000DC5 on the floor after the host deleted FF00083B.
        self.stage_book([0xFF000DC5])
        with patch.object(menus, "opened", return_value=nullcontext()), self.assertRaisesRegex(Failure, "clock stopped"):
            with menus.reading(self.ctx, "host"):
                raise Failure("clock stopped")
        self.ctx.activate_on.assert_called_once_with("host", 0xFF00083B)
        self.assertEqual(self.ctx.console_on.call_args_list[1:], [
            call("host", "FF00083B.disable"), call("host", "FF00083B.markfordelete"),
            call("guest", "FF000DC5.disable"), call("guest", "FF000DC5.markfordelete")])
        self.assertFalse(self.ctx.cleanup_errors)

    def test_a_missing_or_duplicate_book_on_the_guest_fails_before_reading(self):
        for refs in ([], [0xFF000DC5, 0xFF000DC6]):
            with self.subTest(refs=refs), patch.object(menus, "opened", return_value=nullcontext()):
                self.stage_book(refs)
                with self.assertRaisesRegex(Failure, r"\[guest\].*expected one"), menus.reading(self.ctx, "host"):
                    self.fail("the guest has no unique copy of the book")
        self.ctx.activate_on.assert_not_called()

    def test_host_reads_stamina_and_time_in_one_status_per_poll(self):
        self.host.read_status.side_effect = [status(0, 23), status(5.1, 23), status(6, 0, 1)]
        menus.assert_live(self.ctx, "", "Journal Menu")
        self.assertEqual(self.host.read_status.call_args_list, [call(live=True)] * 3)
        self.guest.read_status.assert_not_called()
        self.assertEqual(self.ctx.menu_flags.call_count, 3)
        row = self.ctx.observe.call_args.kwargs["row"]
        self.assertEqual(row, dict(self.live, stamina=6, hour=0, raw_days=1))

    def test_guest_stamina_needs_the_host_clock_even_if_guest_time_advances(self):
        self.host.read_status.side_effect = [status(50, 9)] * 3
        self.guest.read_status.side_effect = [status(10, 11), status(16, 13), status(18, 14)]
        with self.assertRaisesRegex(Failure, "host clock"):
            menus.assert_live(self.ctx, "client", "Journal Menu")
        self.assertEqual(self.host.read_status.call_count, 3)
        self.assertEqual(self.guest.read_status.call_count, 3)

    def test_rewinding_the_clock_is_not_progress(self):
        self.host.read_status.side_effect = [status(10, 11), status(16, 11), status(18, 10)]
        with self.assertRaisesRegex(Failure, "clock did not advance") as caught:
            menus.assert_live(self.ctx, "host", "Journal Menu")
        self.assertIs(type(caught.exception), Failure)

    def test_clock_wait_keeps_the_menu_live_and_stops_on_the_first_violation(self):
        for broken in (dict(flags=None, pauses=0), dict(flags=0, pauses=1), dict(flags=32, pauses=0)):
            with self.subTest(broken=broken):
                self.host.read_status.side_effect = [status(10, 10), status(20, 10), status(22, 11)]
                self.ctx.menu_flags.reset_mock()
                self.ctx.menu_flags.side_effect = [self.live, self.live, broken, self.live]
                with self.assertRaisesRegex(Failure, "closed|pauses") as failure:
                    menus.assert_live(self.ctx, "", "Journal Menu")
                self.assertNotIsInstance(failure.exception, Inconclusive)
                self.assertEqual(self.ctx.menu_flags.call_count, 3)
                self.assertTrue(any(event.kwargs.get("row") == broken for event in self.ctx.observe.call_args_list))

    def test_valid_five_point_gain_is_short_missing_stamina_is_inconclusive(self):
        self.host.read_status.side_effect = [status(10, 12), status(15, 13)]
        with self.assertRaisesRegex(Failure, "gain over 5") as result:
            menus.assert_live(self.ctx, "", "Journal Menu")
        self.assertNotIsInstance(result.exception, Inconclusive)
        self.host.read_status.side_effect = [status(10, 12), status(None, 13)]
        with self.assertRaisesRegex(Inconclusive, "stamina"):
            menus.assert_live(self.ctx, "", "Journal Menu")

    def test_every_freeze_bit_and_independent_pause_count_are_reported(self):
        self.assertEqual(len(rules.running(dict(flags=0x1000021, pauses=1))), 2)
        self.assertTrue(rules.running(dict(flags=None)))
        with self.assertRaises(Missing):
            rules.running(dict(pauses=0))
        with self.assertRaises(Missing):
            rules.running(dict(flags=0))
        self.assertFalse(rules.paused(dict(flags=1, pauses=1)))
        self.assertEqual(len(rules.paused(self.live)), 2)

    def test_both_difficulty_fields_are_judged_in_the_write_response(self):
        self.assertFalse(rules.difficulty(dict(difficulty=0, preference=0), 0))
        self.assertEqual(len(rules.difficulty(dict(difficulty=1, preference=2), 0)), 2)
        with self.assertRaises(Missing):
            rules.difficulty(dict(difficulty=0), 0)

    def test_map_requires_the_model_and_world_controls(self):
        self.assertFalse(rules.model(dict(camera=0, first_person_hidden=False), False))
        self.assertEqual(len(rules.model(dict(camera=8, first_person_hidden=True), False)), 2)
        with self.assertRaises(Missing):
            rules.model(dict(camera=0, first_person_hidden=None))
        world = dict(local_map=False, map_ready=True, menus=["HUD Menu", "MapMenu", "Cursor Menu"])
        self.assertFalse(rules.world_map(world))
        self.assertEqual(len(rules.world_map(dict(world, local_map=True, map_ready=False))), 2)
        self.assertTrue(rules.world_map(dict(world, menus=["MapMenu", "Fader Menu"])))
        local = dict(local_map=True, local_map_ready=True, menus=["MapMenu"])
        self.assertFalse(rules.local_map(local))
        self.assertEqual(len(rules.local_map(dict(local_map=False, local_map_ready=False, menus=[]))), 3)
        for check, row in ((rules.world_map, dict(world, map_ready=None)), (rules.camera, None),
                           (rules.local_map, dict(local, local_map_ready=None))):
            with self.assertRaises(Missing):
                check(row)

    def test_the_map_returns_the_first_person_view_it_hid(self):
        shown = dict(camera=9, hidden=False, menus=["HUD Menu"], local=False)

        def key(who, code):
            if code == TYPED_KEYS["f"][0]:
                shown.update(camera=0)
            elif code == world_map.LOCAL_MAP_KEY:
                shown.update(local=not shown["local"])
            elif code == TAB_KEY:
                shown.update(menus=["HUD Menu"], hidden=False)

        ctx = self.ctx
        ctx.takes_input.return_value = True
        ctx.tap_key.side_effect = key
        ctx.open_world_map.side_effect = lambda who: shown.update(menus=["HUD Menu", "MapMenu"], hidden=True)
        ctx.player_command.side_effect = lambda who, request: dict(state=shown["camera"])
        ctx.menu_flags.side_effect = lambda who, menu: dict(first_person_hidden=shown["hidden"])
        ctx.map_status.side_effect = lambda who: dict(
            local_map=shown["local"], local_map_ready=shown["local"], map_ready=not shown["local"])
        ctx.menus.side_effect = lambda who, required=False: set(shown["menus"])
        self.host.read_status.side_effect = lambda live: dict(menus=shown["menus"])

        with patch.object(menus, "assert_live") as live:
            host_map.player_reads_both_maps(ctx, "host")
        self.assertEqual(live.call_args_list, [call(ctx, "host", "MapMenu")] * 2)
        self.assertEqual([entry.args for entry in ctx.tap_key.call_args_list], [
            ("host", TYPED_KEYS["f"][0]), ("host", 0x26), ("host", 0x26), ("host", TAB_KEY)])
        self.assertEqual(ctx.cleanup_errors, [])

        # Closing the map leaves the arms hidden.
        ctx.tap_key.side_effect = lambda who, code: (
            key(who, code) if code != TAB_KEY else shown.update(menus=["HUD Menu"]))
        with patch.object(menus, "assert_live"), self.assertRaisesRegex(Failure, "first-person model hidden True"):
            host_map.player_reads_both_maps(ctx, "host")

        shown.update(hidden=None)
        ctx.open_world_map.reset_mock()
        with self.assertRaisesRegex(Inconclusive, "first_person_hidden"):
            host_map.player_reads_both_maps(ctx, "host")
        ctx.open_world_map.assert_not_called()

    def test_the_offline_journal_must_pause_and_the_guest_rejoins(self):
        ctx = self.ctx
        ctx.takes_input.return_value = True
        self.guest.read_status.return_value = dict(menus=["Journal Menu"])
        ctx.menus.return_value = set()
        ctx.menu_flags.return_value = dict(flags=1, pauses=1)
        host_map.guest_reads_offline(ctx)
        ctx.menu_flags.return_value = self.live
        with self.assertRaisesRegex(Failure, "offline journal"):
            host_map.guest_reads_offline(ctx)
        self.assertEqual(ctx.rejoin_client.call_count, 2)

    def test_world_map_opened_without_controls_still_closes(self):
        ctx = self.ctx
        ctx.takes_input.return_value = True
        ctx.player_command.return_value = dict(state=0)
        ctx.menu_flags.return_value = dict(first_person_hidden=False)
        ctx.open_world_map.side_effect = Failure("no controls")
        ctx.menus.return_value = {"MapMenu"}
        self.guest.read_status.return_value = dict(menus=[])
        with self.assertRaisesRegex(Failure, "no controls"):
            host_map.player_reads_both_maps(ctx, "guest")
        ctx.tap_key.assert_called_once_with("guest", TAB_KEY)
        self.assertFalse(ctx.cleanup_errors)

    def test_guest_difficulty_is_judged_from_the_reply_to_the_change(self):
        self.ctx.difficulty.return_value = 0
        for reply in (dict(difficulty=1, preference=0), dict(difficulty=0, preference=1)):
            self.ctx.player_command.reset_mock()
            self.ctx.player_command.return_value = reply
            shown = menus.Journal(self.ctx, "guest", menus.JOURNAL)
            shown.try_other_difficulty()
            with self.assertRaisesRegex(Failure, "keeps the host's difficulty"):
                shown.expect_host_difficulty()
            self.ctx.player_command.assert_called_once_with("guest", {"cmd": "difficulty", "value": 1})
        shown.tried = dict(difficulty=0)
        with self.assertRaises(Inconclusive):
            shown.expect_host_difficulty()

    def test_known_pause_or_closed_journal_wins_over_a_gap_in_the_other_field(self):
        self.assertTrue(rules.running(dict(flags=0x20)))
        self.assertTrue(rules.running(dict(pauses=1)))
        self.assertTrue(rules.journals(dict(host=None, guest=[])))
        self.assertTrue(rules.merchant_menus(dict(trader=None, other=["BarterMenu"])))
        self.assertTrue(rules.difficulty(dict(difficulty=1), 0))
        self.assertTrue(rules.paused(dict(flags=0)))
        self.assertTrue(rules.goodbye(dict(host=True)))
        self.assertTrue(rules.locks(dict(host=None, guest=dict(locked=False)), True))
        self.assertTrue(rules.purchase(dict(other=(22, 1)), dict(trader=(21, 1), other=(21, 1))))

    def test_lock_and_journal_checks_need_both_readings(self):
        self.assertFalse(rules.locks(dict(host=dict(locked=False), guest=dict(locked=False)), False))
        with self.assertRaises(Missing):
            rules.locks(dict(host=dict(locked=False), guest=None), False)
        self.assertEqual(len(rules.locks(dict(guest=dict(has_lock=False, locked=False, lock_level=0)), True)), 3)
        self.assertFalse(rules.journals(dict(host=["Journal Menu"], guest=["Journal Menu"])))
        self.assertEqual(len(rules.journals(dict(host=[], guest=[]))), 2)
        self.assertFalse(rules.height(dict(position=[1, 0, 301]), 100, 200, falling=False))
        self.assertTrue(rules.height(dict(position=[1, 0, 180]), 100, 80, falling=True))


class Falling(unittest.TestCase):
    """The guest scenario's second round with scripted heights and one real menu stack a game."""

    def setUp(self):
        self.ctx = ctx = Mock(wait_for=polls(1), failure=Failure, cleanup_errors=[])
        self.menus = {"host": ["HUD Menu"], "guest": ["HUD Menu"]}
        ctx.takes_input.return_value = True
        ctx.tap_key.side_effect = self.key
        ctx.game.side_effect = lambda who: Mock(read_status=lambda live: self.status(who))
        ctx.menus.side_effect = lambda who, required=False: set(self.menus[who])
        ctx.spawn_host_npc.return_value = (41, 7, 51)
        ctx.host_npc_state.return_value = dict(position=[1, 2, 100])
        self.height = 100

    def key(self, who, code):
        self.menus[who] = ["HUD Menu", "Journal Menu"] if code == ESCAPE_KEY else ["HUD Menu"]

    def status(self, who):
        at = [1, 2, self.height]
        return dict(menus=self.menus[who], player=dict(local_actors={"41": dict(position=at)}),
                    actors={"51": dict(actual=at)})

    def play(self, heights):
        """Each height lasts until a wait has read it."""
        def observe(label, poll, seconds, *, explain=None):
            if "Amren" in label:
                self.height = 100 + next(heights)
            return polls(1)(label, poll, seconds, explain=explain)

        self.ctx.wait_for = observe
        guest_journal.both_read_while_amren_falls(self.ctx)

    def test_both_games_see_him_lifted_then_landed_under_open_journals(self):
        self.play(iter([400, 350, 20, 20]))
        self.ctx.player_command.assert_called_once_with(
            "host", {"cmd": "move_actor", "actor": 41, "position": [1, 2, 500]})
        self.assertEqual(self.menus, {"host": ["HUD Menu"], "guest": ["HUD Menu"]})
        self.ctx.remove_host_npc.assert_called_once_with(41)
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_an_npc_frozen_in_the_air_on_the_guest_fails(self):
        with self.assertRaisesRegex(Failure, "guest.*fall"):
            self.play(iter([400, 350, 20, 350]))

    def test_a_journal_closing_during_the_fall_fails_at_once(self):
        self.ctx.player_command.side_effect = lambda *args: self.menus.update(guest=["HUD Menu"])
        with self.assertRaisesRegex(Failure, "guest"):
            self.play(iter([400, 350, 20, 20]))

    def test_a_missing_floor_never_lifts_the_npc(self):
        self.ctx.host_npc_state.return_value = {}
        with self.assertRaises(Inconclusive):
            self.play(iter([]))
        self.ctx.player_command.assert_not_called()


class LostMerchant(unittest.TestCase):
    def setUp(self):
        self.ctx = ctx = Mock(wait_for=polls(1), failure=Failure, cleanup_errors=[])
        self.open, self.closes = [], True
        ctx.spawn_host_npc.return_value = (41, 7, 51)
        ctx.client_on_host.return_value = 0x61
        ctx.game.return_value.read_status.side_effect = lambda live: dict(menus=self.open)
        ctx.menus.side_effect = lambda who, required=False: set(self.open)
        ctx.takes_input.side_effect = lambda who: not self.open
        ctx.player_script_call.side_effect = lambda *args, **kw: self.open.append("BarterMenu")
        ctx.console_on.side_effect = lambda *args: self.open.clear() if self.closes else None

    def test_the_shop_closes_and_input_returns_without_a_key(self):
        target_goes.run(self.ctx)
        self.assertEqual(self.ctx.console_on.call_args_list, [
            call("host", "29.moveto 61 700 0 0"), call("host", "29.kill")])
        self.ctx.player_script_call.assert_called_with("guest", "Actor", "ShowBarterMenu", on=51)
        self.ctx.tap_key.assert_not_called()
        self.assertEqual(self.ctx.remove_host_npc.call_count, 2)

    def test_a_shop_left_open_fails_and_is_closed_for_the_next_scenario(self):
        self.closes = False
        self.ctx.tap_key.side_effect = lambda *args: self.open.clear()
        with self.assertRaisesRegex(Failure, "on its own"):
            target_goes.run(self.ctx)
        self.ctx.tap_key.assert_called_once_with("guest", TAB_KEY)

    def test_a_closed_shop_that_still_swallows_input_fails(self):
        self.ctx.takes_input.side_effect = None
        self.ctx.takes_input.return_value = False
        with self.assertRaisesRegex(Failure, "takes input after BarterMenu"):
            target_goes.run(self.ctx)

    def test_an_unreadable_menu_stack_is_not_a_closed_shop(self):
        self.ctx.console_on.side_effect = lambda *args: setattr(self, "open", None)
        self.ctx.menus.side_effect = lambda who, required=False: set()
        with self.assertRaises(Inconclusive):
            target_goes.run(self.ctx)


class LockedDoor(unittest.TestCase):
    def setUp(self):
        self.ctx = ctx = Mock(wait_for=polls(1), failure=Failure, cleanup_errors=[])
        self.door = dict(open_state=locks.DOOR_CLOSED, has_lock=False, locked=False, lock_level=0)
        self.guest_door, self.open = None, []
        ctx.inner_door.return_value = 77
        ctx.door_lock.return_value = (False, None)
        ctx.door_state.return_value = locks.DOOR_CLOSED
        ctx.cell_objects.side_effect = lambda who: {
            77: self.guest_door if who == "guest" and self.guest_door else self.door}
        ctx.lock_on.side_effect = lambda who, ref, locked, level: self.door.update(
            has_lock=True, locked=locked, lock_level=level)
        ctx.item_count.return_value = 0
        ctx.activate_ref.side_effect = lambda *args: self.open.append("Lockpicking Menu")
        ctx.game.return_value.read_status.side_effect = lambda live: dict(menus=self.open)
        ctx.menus.side_effect = lambda who, required=False: set(self.open)
        ctx.player_command.side_effect = self.unlock

    def unlock(self, who, request):
        self.assertEqual((who, request), ("guest", {"cmd": "crime", "action": "lock_unlock"}))
        self.ctx.wait_for_lockpick.assert_called_once_with("guest")
        self.open.clear()
        self.door["locked"] = False

    def test_the_guest_aims_with_real_input_and_the_old_lock_returns(self):
        guest_lockpick.run(self.ctx)
        self.ctx.activate_ref.assert_called_once_with("guest", 77, "the locked door")
        self.assertEqual(self.ctx.console_on.call_args_list, [
            call("guest", "player.additem A 1"), call("guest", "player.removeitem A 1")])
        self.assertEqual(self.ctx.lock_on.call_args_list, [call("host", 77, True, 25), call("host", 77, False, 0)])
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_a_door_still_locked_on_the_guest_fails(self):
        self.ctx.activate_ref.side_effect = lambda *args: (
            self.open.append("Lockpicking Menu"), setattr(self, "guest_door", dict(self.door)))
        with self.assertRaisesRegex(Failure, "guest locked True"):
            guest_lockpick.run(self.ctx)

    def test_a_lock_that_never_builds_is_not_picked(self):
        self.ctx.wait_for_lockpick.side_effect = Failure("lock_not_built")
        self.ctx.tap_key.side_effect = lambda *args: self.open.clear()
        with self.assertRaisesRegex(Failure, "lock_not_built"):
            guest_lockpick.run(self.ctx)
        self.ctx.player_command.assert_not_called()
        self.ctx.tap_key.assert_called_once_with("guest", TAB_KEY)

    def test_an_aim_that_misses_is_not_a_lock_failure(self):
        self.ctx.activate_ref.side_effect = Failure("nothing under the crosshair")
        with self.assertRaisesRegex(Inconclusive, "aiming"):
            guest_lockpick.run(self.ctx)
        self.ctx.lock_on.assert_called_with("host", 77, False, 0)

    def test_an_open_door_is_shut_first(self):
        self.door["open_state"] = 1
        self.ctx.door_state.return_value = 1
        with self.assertRaisesRegex(Inconclusive, "open state 1"):
            guest_lockpick.run(self.ctx)
        self.assertEqual([entry.args[0] for entry in self.ctx.object_command.call_args_list], ["host", "guest"])
        self.ctx.lock_on.assert_not_called()

    def test_the_host_checks_every_kind_of_menu(self):
        visited = []

        def activity(name):
            return Mock(return_value=nullcontext(Mock(expect_world_runs=lambda: visited.append(name))))

        names = ("reading", "training", "trading", "cooking")
        with patch.multiple(host_menus, host_picks_a_lock=Mock(side_effect=lambda ctx: visited.append("lock")),
                            **{name: activity(name) for name in names}):
            host_menus.run(self.ctx)
        self.assertEqual(visited, [*names, "lock"])


class OpenedContainer(unittest.TestCase):
    def test_it_is_closed_only_while_open_whatever_stopped_the_reading(self):
        for open_now, presses in (({"ContainerMenu"}, 1), (set(), 0)):
            ctx = Mock(failure=Failure, wait_for=polls(1), cleanup_errors=[])
            ctx.menus.return_value = open_now
            ctx.game.return_value.read_status.side_effect = [dict(menus=["ContainerMenu"]), dict(menus=[])]
            with patch.object(menus, "chest_list", side_effect=Inconclusive("list state unreadable")), \
                    self.assertRaisesRegex(Inconclusive, "list state"), menus.opened_container(ctx, "guest", 10):
                self.fail("the lists never showed")
            ctx.activate_on.assert_called_once_with("guest", 10)
            self.assertEqual(ctx.tap_key.call_args_list, [call("guest", TAB_KEY)] * presses)


def texts(*names):
    return dict(ok=True, value=list(names))


class ShopAndChest(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=polls(1), failure=Failure, cleanup_errors=[])
        self.host, self.guest = Mock(), Mock()
        self.ctx.game.side_effect = lambda game: self.guest if game in ("client", "guest") else self.host

    @staticmethod
    def actor(scene, process=0):
        return dict(ok=True, actor=dict(ai_state=dict(scene=scene), mod=dict(process_level=process)))

    def scenes(self, copy):
        with patch.object(belethor, "BELETHOR", 71):
            return belethor.Counter(self.ctx, copy).scenes()

    def test_scene_uses_gameplay_on_owner_copy_and_original_once_per_form(self):
        self.host.rpc.return_value = self.actor(23)
        self.guest.rpc.side_effect = [self.actor(24), self.actor(25)]
        row = self.scenes(72)
        self.host.rpc.assert_called_once_with({"cmd": "actor", "actor": 71})
        self.assertEqual(self.guest.rpc.call_args_list,
                         [call({"cmd": "actor", "actor": ref}) for ref in (71, 72)])
        self.assertEqual(len(rules.scenes(json.loads(json.dumps(row)))), 2)
        row["guest"]["47"]["scene"] = 23
        self.assertEqual(len(rules.scenes(row)), 1)
        row["guest"]["48"]["scene"] = 23
        self.assertFalse(rules.scenes(row))
        del row["guest"]["48"]
        with self.assertRaises(Missing):
            rules.scenes(row)
        row["guest"]["47"]["scene"] = 0
        self.assertTrue(rules.scenes(row))

    def test_real_zero_scene_is_distinct_from_lost_actor_process_or_reading(self):
        self.host.rpc.return_value = self.guest.rpc.return_value = self.actor(0)
        row = self.scenes(71)
        self.assertFalse(rules.scenes(row))
        self.guest.rpc.assert_called_once_with({"cmd": "actor", "actor": 71})
        for reply in (None, dict(ok=False), self.actor(None), self.actor(0, -1),
                      dict(ok=True, actor=dict(mod=dict(runtime={}))), self.actor(False)):
            self.guest.rpc.return_value = reply
            with self.subTest(reply=reply), self.assertRaises(Missing):
                rules.scenes(self.scenes(71))

    def test_returned_conversation_must_be_belethors_and_take_another_choice(self):
        state = dict(menu=True, speaker=71, swf=dict(state=1, allow_progress=1), speaker_talking=False)
        counter = belethor.Counter(self.ctx, 71)
        self.ctx.dialogue.return_value = state
        counter.expect_conversation_continues()
        self.ctx.dialogue.return_value = dict(state, speaker=99, speaker_talking=True)
        with self.assertRaisesRegex(Failure, "speaker.*talking"):
            counter.expect_conversation_continues()
        self.ctx.dialogue.return_value = dict(state, swf=None)
        with self.assertRaises(Inconclusive):
            counter.expect_conversation_continues()

    def test_a_purchase_records_why_without_changing_its_verdict(self):
        self.host.read_status.return_value = dict(menus=["HUD Menu"])
        self.guest.read_status.return_value = dict(menus=["BarterMenu"])
        for paid, fails in ((93, False), (100, True)):
            with self.subTest(paid=paid), patch.object(menus, "record_purchase", side_effect=self.record) as record:
                self.recorded = []
                self.ctx.tap_key.reset_mock()
                self.ctx.hud_messages.return_value = ["old"]
                self.ctx.menu_var.side_effect = [1.0, 2.0, 7.0] + [0.0] * 4
                self.ctx.item_count.side_effect = [100] + [paid] * 4
                if fails:
                    with self.assertRaisesRegex(Failure, "the purse still holds 100"):
                        menus.buy_first(self.ctx, "guest")
                else:
                    menus.buy_first(self.ctx, "guest")
                record.assert_called_once_with(self.ctx, "guest", ["old"])
                # Both presses are over before anything is recorded.
                self.assertEqual(self.recorded, [[call("guest", MENU_RIGHT_KEY), call("guest", ACTIVATE_KEY)]])

    def record(self, *_):
        self.recorded.append(list(self.ctx.tap_key.call_args_list))

    def test_an_unreadable_explanation_is_kept_as_such(self):
        self.ctx.menu_flags.side_effect = Failure("busy")
        self.ctx.menu_var.side_effect = ["Torch", 1.0, True]
        self.ctx.hud_messages.side_effect = Inconclusive("no HUD message list")
        with patch.object(menus, "sample") as kept:
            menus.record_purchase(self.ctx, "guest", [])
        row = kept.call_args.args[2]
        self.assertEqual(row["entry"], dict(text="Torch", count=1.0, enabled=True))
        self.assertEqual((row["menu_till"], row["messages"]), ("no reading: busy", "no reading: no HUD message list"))

    @patch.object(menus, "record_purchase", new=Mock())
    def test_guest_purchase_press_and_quantity_confirmation_remain_separate(self):
        self.host.read_status.return_value = dict(menus=["HUD Menu"])
        self.guest.read_status.return_value = dict(menus=["BarterMenu"])
        for prompt, paid in ((100.0, 100), (0.0, 93)):
            self.ctx.tap_key.reset_mock()
            self.ctx.menu_var.side_effect = [1.0, 2.0, 7.0, prompt]
            self.ctx.item_count.side_effect = [100, paid]
            self.ctx.skill.side_effect = [(20, 1), (31, 0)]
            menus.buy_first(self.ctx, "guest")
            menus.expect_speech(self.ctx, "guest", dict(trader=(30, 9), other=(20, 1)))
            keys = [MENU_RIGHT_KEY, ACTIVATE_KEY] + ([ENTER_KEY] if prompt else [])
            self.assertEqual(self.ctx.tap_key.call_args_list, [call("guest", key) for key in keys])

    @patch.object(menus, "record_purchase", new=Mock())
    def test_wrong_player_or_vanished_shop_fails_before_a_second_purchase(self):
        self.assertEqual(len(rules.purchase(dict(trader=[1, 2], other=[1, 3]), dict(trader=[1, 2], other=[1, 2]))), 2)
        self.host.read_status.return_value = dict(menus=[])
        self.guest.read_status.return_value = dict(menus=["BarterMenu"])
        with self.assertRaisesRegex(Failure, "trader.*other player"):
            menus.buy_first(self.ctx, "host")
        self.ctx.tap_key.assert_not_called()
        self.assertEqual(self.host.read_status.call_count, 1)
        self.assertEqual(self.guest.read_status.call_count, 1)

    @patch.object(menus, "record_purchase", new=Mock())
    def test_missing_quantity_observation_cannot_dispatch_buy_again(self):
        self.host.read_status.return_value = dict(menus=["BarterMenu"])
        self.guest.read_status.return_value = dict(menus=[])
        self.ctx.menu_var.side_effect = [1, 2, 6, None]
        self.ctx.item_count.side_effect = [100, 100]
        # An unreadable slider and no payment: no verdict, and never a second Buy.
        with self.assertRaisesRegex(Inconclusive, "unreadable quantity prompt"):
            menus.buy_first(self.ctx, "host")
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("host", MENU_RIGHT_KEY), call("host", ACTIVATE_KEY)])

    def test_a_press_with_no_prompt_and_no_payment_fails_naming_purse_and_price(self):
        # dialogue-guest-barter-return-accepts-choice, 2026-12-18 09:31: one read straight after the press got nothing.
        self.assertFalse(rules.purchase_step(dict(prompt=None, gold=129, before=140, price=11)))
        self.assertFalse(rules.purchase_step(dict(prompt=100.0, gold=140, before=140, price=11)))
        self.assertEqual(rules.purchase_step(dict(prompt=0.0, gold=140, before=140, price=271)),
                         ["no quantity prompt and the purse still holds 140 (price 271)"])
        for unread in (None, "?", True):
            with self.subTest(prompt=unread), self.assertRaises(Missing):
                rules.purchase_step(dict(prompt=unread, gold=140, before=140, price=271))

    def test_highlight_must_move_to_the_named_row_before_the_next_input(self):
        self.guest.rpc.return_value = texts("Gold", "$Sweet Roll (2)")
        start = [0.0, "Gold"]
        self.ctx.menu_var.side_effect = [*start, 1.0, "$Sweet Roll (2)"]
        DialogueActions.select_entry(self.ctx, "client", "ContainerMenu", "items", "sweet roll")
        self.ctx.tap_key.assert_called_once_with("client", DOWN_KEY)
        self.ctx.menu_var.side_effect = [*start, None]
        self.ctx.tap_key.reset_mock()
        with self.assertRaises(Inconclusive):
            DialogueActions.select_entry(self.ctx, "client", "ContainerMenu", "items", "sweet roll")
        self.ctx.tap_key.assert_called_once_with("client", DOWN_KEY)
        self.guest.rpc.return_value = texts("Gold")
        with self.assertRaisesRegex(Failure, "absent"):
            DialogueActions.select_entry(self.ctx, "client", "ContainerMenu", "items", "sweet roll")

    def test_the_pockets_wait_once_for_the_shown_list_to_name_the_item(self):
        # guest-pickpockets-lucan 20261219-170815: the copy's pockets listed before the host's sweet roll arrived.
        self.ctx.wait_for = polls(4)
        wait = lambda: inventory.container_lists(self.ctx, "client", "sweet roll")
        old = texts("Gold", "Iron Dagger")
        self.ctx.menu_var.side_effect = [1.0, 2.0, 2.0]  # opening, the copy's old list, then the host's
        self.guest.rpc.side_effect = [old, texts("Gold", "Iron Dagger", "$Sweet Roll (2)")]
        wait()
        self.ctx.menu_var.side_effect = None
        self.ctx.menu_var.return_value = 2.0
        self.guest.rpc.side_effect = [old] * 4  # readable to the end, never the roll: a failure
        with self.assertRaisesRegex(Failure, r"sweet roll is absent \(\['Gold', 'Iron Dagger'\]\)"):
            wait()
        for unreadable in (texts("Gold", None), dict(ok=True, value=None), dict(ok=False, error="unknown command"), None):
            self.guest.rpc.side_effect = [unreadable] * 4
            with self.assertRaises(Inconclusive):
                wait()
        self.ctx.menu_var.return_value = None  # no list state
        with self.assertRaises(Inconclusive):
            wait()
        self.ctx.tap_key.assert_not_called()

    def test_a_take_is_measured_from_the_pockets_the_open_menu_shows(self):
        # guest-pickpockets-lucan 20261219-1909..1910 x3: the copy held its own roll (fewer) before the menu opened; after
        # the host's arrived and one was taken the sum was still larger, so the wait never ended. The guest had the roll.
        from .actions.play_verbs import PlayerVerbs
        own, filled, taken = {0xF: 5, 0x64B43: 1}, {0xF: 13, 0x64B3D: 2}, {0xF: 13, 0x64B3D: 1}

        ctx = Mock(wait_for=polls())
        ctx.verb_trace.return_value = nullcontext(Mock(entries=[], dir=Path("trace")))
        ctx.menus.return_value = set()
        ctx.menu_var.return_value = 2
        ctx.game.return_value.rpc.return_value = texts("Sweet Roll")
        ctx.container_items.side_effect = lambda *_: (taken if ctx.tap_key.called else filled if ctx.select_entry.called
                                                      else own)
        self.assertEqual(PlayerVerbs.pickpocket(ctx, "client", "lucan", "Sweet Roll")["took"], 1)
        reads = [c for c in ctx.method_calls if c[0] in ("container_items", "select_entry", "tap_key")]
        self.assertEqual([c[0] for c in reads][:3], ["select_entry", "container_items", "tap_key"])

    def test_live_chest_distinguishes_empty_missing_text_and_closed_menu(self):
        self.host.read_status.return_value = dict(menus=["ContainerMenu"])
        self.host.rpc.side_effect = [texts("Sweet Roll (2)"), texts(), dict(ok=True, value=None), texts(None)]

        def problems():
            return rules.listed_stacks(menus.item_list(self.ctx, "", "ContainerMenu"), "Sweet Roll", 1)

        self.assertFalse(problems())
        self.assertTrue(problems())
        for _ in range(2):
            with self.assertRaises(Missing):
                problems()
        self.host.read_status.return_value = dict(menus=[])
        with self.assertRaisesRegex(Failure, "closed"):
            problems()

    def shop(self):
        """Belethor's shop, where each choice opens barter for the guest and each Tab closes it."""
        ctx, shopping = self.ctx, []
        ctx.actor_state.return_value = dict(placement=dict(has_3d=True), mod=dict(fade_state=0), ai=dict(talking=False))
        ctx.host_npc_state.return_value = dict(session_id=12)
        ctx.copy_of.return_value = 72
        ctx.carried_gold.return_value = dict(host=10, guest=10, record=10)
        ctx.dialogue.return_value = dict(speaker=72, menu=True, speaker_talking=False,
                                         swf=dict(state=1, allow_progress=1),
                                         options=[dict(topic=5, info=6, text="For sale")])
        ctx.skill.return_value = (20, 1)
        self.host.read_status.return_value = dict(menus=["HUD Menu"])
        self.guest.read_status.side_effect = lambda live: dict(menus=list(shopping))
        ctx.menus.side_effect = lambda who, required=False: set(shopping)
        ctx.pick_with_keys.side_effect = lambda *args: shopping.append("BarterMenu")
        ctx.tap_key.side_effect = lambda *args: shopping.clear()
        self.host.rpc.return_value = self.guest.rpc.return_value = self.actor(0)
        return ctx

    def test_guest_trades_twice_in_one_conversation_and_once_after_goodbye(self):
        ctx = self.shop()
        with patch.object(belethor, "buy_first") as buy, patch.object(belethor, "expect_speech") as gained:
            barter_return.run(ctx)
        self.assertEqual(buy.call_args_list, [call(ctx, "guest")] * 3)
        self.assertEqual(gained.call_args_list, [call(ctx, "guest", dict(trader=(20, 1), other=(20, 1)))] * 3)
        self.assertEqual(ctx.activate_on.call_args_list, [call("guest", 72)] * 2)
        self.assertEqual(ctx.pick_with_keys.call_args_list, [call("guest", 5)] * 3)
        self.assertEqual(ctx.tap_key.call_args_list, [call("guest", TAB_KEY)] * 3)
        ctx.set_golds.assert_called_once_with({"": 10, "client": 10})
        self.assertFalse(ctx.cleanup_errors)

    def test_barter_opening_for_the_host_fails_before_a_purchase(self):
        ctx = self.shop()
        self.host.read_status.return_value = dict(menus=["BarterMenu"])
        with patch.object(belethor, "buy_first") as buy, self.assertRaisesRegex(Failure, "other player"):
            barter_return.run(ctx)
        buy.assert_not_called()

    def test_the_host_cannot_inherit_barter_when_the_guest_tabs_out(self):
        ctx = self.shop()
        self.host.read_status.side_effect = [dict(menus=[]), dict(menus=["BarterMenu"])]
        with (patch.object(belethor, "buy_first"), patch.object(belethor, "expect_speech"),
              self.assertRaisesRegex(Failure, "other player") as caught):
            barter_return.run(ctx)
        self.assertIs(type(caught.exception), Failure)
        ctx.pick_with_keys.assert_called_once_with("guest", 5)

    def test_a_missing_merchant_id_returns_home_before_touching_the_purses(self):
        ctx = self.shop()
        ctx.host_npc_state.return_value = dict(session_id=True)
        with self.assertRaises(Inconclusive):
            barter_return.run(ctx)
        ctx.set_party_gold.assert_not_called()
        ctx.set_golds.assert_not_called()
        self.assertEqual(ctx.both_go.call_args_list, [call(belethor.STORE), call(belethor.HOME_CELL)])

    def test_belethor_still_talking_delays_the_next_greeting(self):
        ctx = self.shop()
        counter = belethor.Counter(ctx, 72)
        counter.expect_goodbye_finished()
        ctx.actor_state.return_value = dict(ai=dict(talking=True))
        with self.assertRaisesRegex(Failure, "host talking.*guest talking"):
            counter.expect_goodbye_finished()
        ctx.actor_state.return_value = {}
        with self.assertRaises(Inconclusive):
            counter.expect_goodbye_finished()
