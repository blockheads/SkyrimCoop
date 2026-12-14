"""Exercise the shared rest controls and world probes without launching Skyrim."""
import json
import unittest
from unittest.mock import Mock, call

from .actions.world import WorldActions
from .checks import Missing, story, world
from .common import HOME_CELL, MENU_ACCEPT_KEY, MENU_RIGHT_KEY, WAIT_KEY
from .errors import Inconclusive, TestFailure as Failure
from .registrations import register_flows
from .registry import Registry
from .scenarios import story as events, world as rest
from .test_live_oracles import wait


MORNING = dict(day=1, month=0, year=202, raw_days=9, hour=2.5, days_passed=9.1)


class RestControls(unittest.TestCase):
    def setUp(self):
        self.ctx = ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.game.return_value.read_status.return_value = dict(
            player_id=1, session=dict(world_ready=True), player=dict(has_3d=True), menus=["HUD Menu"], kill_camera=False)
        ctx.shared_wait_menu.side_effect = lambda game: WorldActions.shared_wait_menu(ctx, game)
        ctx.begin_shared_wait.side_effect = lambda *args, **kw: WorldActions.begin_shared_wait(ctx, *args, **kw)
        ctx.shared_wait_roundtrip.side_effect = lambda *args, **kw: WorldActions.shared_wait_roundtrip(ctx, *args, **kw)
        ctx.game_state.side_effect = [dict(wait_hours=n) for n in (1, 2, 3, 4, 4, 4)] + [dict(pauses=0)] * 2
        ctx.player_snapshot.side_effect = [dict(values=dict(health=h)) for h in (95, 70, 94.5)]
        ctx.calendar.side_effect = [dict(hour=22.5), dict(raw_days=8), MORNING, MORNING, MORNING]
        self.registry = Registry()
        register_flows(self.registry)

    def test_gate_moves_the_slider_once_per_change_and_confirms_once(self):
        ctx = self.ctx
        ctx.menu_var.side_effect = ["Wait how long?", False, True, "WAIT?", 1.0]
        self.registry["shared-wait-guest"].run(ctx)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", WAIT_KEY)] +
                         [call("client", MENU_RIGHT_KEY)] * 3 + [call("client", MENU_ACCEPT_KEY)])
        self.assertEqual(ctx.game_state.call_count, 8)
        self.assertEqual(ctx.calendar.call_count, 5)
        self.assertEqual(ctx.player_snapshot.call_count, 3)
        self.assertEqual(ctx.cleanup_errors, [])
        for entry in ctx.observe.call_args_list:
            json.dumps(entry.kwargs)

    def test_host_sleep_uses_the_bed_and_restores_zero_ownership(self):
        ctx = self.ctx
        ctx.menu_var.side_effect = ["Rest?", 1, "Rest?", True]
        ctx.player_command.side_effect = [dict(owner=value) for value in (0, 7, 7, 0, 0)]
        self.registry["shared-sleep-host"].run(ctx)
        ctx.activate_on.assert_called_once_with("", 0x5EDA7)
        self.assertEqual(ctx.tap_key.call_args_list, [call("", MENU_RIGHT_KEY)] * 3 + [call("", MENU_ACCEPT_KEY)])
        self.assertEqual(ctx.console_on.call_args_list[-1], call("", "0005EDA7.setownership 00000000"))
        self.assertEqual(ctx.cleanup_errors, [])

    def test_stuck_slider_is_a_failure_without_an_extra_poll_or_another_press(self):
        ctx = self.ctx
        ctx.game_state.side_effect = [dict(wait_hours=1)] * 4
        with self.assertRaisesRegex(Failure, "slider at 1") as error:
            WorldActions.wait_hours(ctx, "client", 2)
        self.assertIs(type(error.exception), Failure)
        self.assertEqual(ctx.game_state.call_count, 4)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", WAIT_KEY), call("client", MENU_RIGHT_KEY)])
        self.assertEqual(ctx.observe.call_args.kwargs["row"], {"hours": 1})

    def test_open_rest_menu_without_slider_is_unreadable_even_when_sleeping_is_false(self):
        self.ctx.game_state.side_effect = [dict(pauses=0), dict(sleeping=False), dict(sleeping=False, wait_hours=1)]
        self.assertFalse(self.ctx.shared_wait_menu(""))
        with self.assertRaisesRegex(Inconclusive, "slider"):
            self.ctx.shared_wait_menu("")
        self.assertTrue(self.ctx.shared_wait_menu(""))

    def test_rest_setup_without_owner_never_changes_ownership(self):
        ctx = self.ctx
        ctx.player_command.return_value = {}
        with self.assertRaisesRegex(Inconclusive, "owner"):
            rest.scenario_shared_sleep_host(ctx)
        ctx.console_on.assert_not_called()
        ctx.both_go.assert_called_with(HOME_CELL)

    def test_wrong_prompt_survives_cleanup_failure(self):
        ctx = self.ctx
        ctx.menu_var.side_effect = ["Rest?", True, "Wait how long?"]
        ctx.player_command.side_effect = [dict(owner=7)] * 5
        ctx.both_go.side_effect = [None, OSError("return home")]
        with self.assertRaisesRegex(Failure, "guest.*rest.*Wait"):
            rest.scenario_shared_sleep_host(ctx)
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["return home"])

    def test_missing_damage_reading_never_counts_as_zero_health(self):
        ctx = self.ctx
        ctx.player_snapshot.side_effect = [dict(values=dict(health=90)), {}, {}, {}]
        with self.assertRaises(Inconclusive):
            rest.scenario_shared_wait_guest(ctx)
        ctx.begin_shared_wait.assert_not_called()

    def sleep_listener(self, after_wait, *, truncated=False):
        ctx = self.ctx
        ctx.quest_running.return_value = True
        ctx.script_var.side_effect = [0x4B2D9, False, 0xAB, 1, 2, 3]
        ctx.player_record.side_effect = [dict(spells=spells) for spells in
                                         (["0:2"], [], after_wait, ["0:1"], ["0:1"], ["0:2"])]
        ctx.shared_wait_menu.side_effect = None
        ctx.shared_wait_menu.return_value = False
        ctx.begin_shared_wait.side_effect = None
        ctx.game.return_value.rpc.return_value = dict(ok=True, stacks=[], truncated=truncated)
        ctx.player_command.side_effect = [dict(owner=value) for value in (0, 7, 7, 0, 0)]
        rest.scenario_guest_sleep_fires_host_script(ctx)

    def test_guest_wait_then_sleep_grants_new_bonus_and_restores_old_one(self):
        self.sleep_listener([])
        self.assertEqual(self.ctx.begin_shared_wait.call_args_list, [
            call("client", 1), call("client", 4, True)])
        self.assertIn(call("", "player.removespell 00000001"), self.ctx.console_on.call_args_list)
        self.assertIn(call("", "player.addspell 00000002"), self.ctx.console_on.call_args_list)
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_wait_bonus_stops_the_test_before_sleep(self):
        with self.assertRaisesRegex(Failure, "guest wait grants no"):
            self.sleep_listener(["0:1"])
        self.ctx.begin_shared_wait.assert_called_once_with("client", 1)
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_truncated_vm_cannot_prove_sleep_script_finished(self):
        with self.assertRaisesRegex(Inconclusive, "truncated"):
            self.sleep_listener([], truncated=True)
        self.assertEqual(self.ctx.cleanup_errors, [])


class WorldReadings(unittest.TestCase):
    def test_calendar_midnight_and_every_calendar_difference(self):
        self.assertFalse(world.next_morning(MORNING, 8))
        self.assertEqual(len(world.next_morning(dict(MORNING, hour=3, raw_days=10), 8)), 2)
        self.assertFalse(world.calendar_problems(dict(host=MORNING, guest=dict(MORNING, days_passed=9.1006))))
        guest = dict(day=2, month=1, year=203, raw_days=10, days_passed=10)
        self.assertEqual(len(world.calendar_problems(dict(host=MORNING, guest=guest))), 5)
        with self.assertRaisesRegex(Missing, "day"):
            world.calendar_problems(dict(host={"days_passed": 1}, guest={"days_passed": 1}))
        self.assertTrue(world.calendar_problems(dict(host=dict(MORNING, days_passed=0),
                                                     guest=dict(MORNING, days_passed=1 / 1440))))

    def test_health_limits_require_real_damage_and_allow_half_a_point(self):
        self.assertTrue(world.rest_health(30))
        self.assertTrue(world.rest_health(80, 100))
        self.assertFalse(world.rest_health(79.99, 100))
        self.assertTrue(world.rest_health(99.49, 100, restored=True))
        self.assertFalse(world.rest_health(99.5, 100, restored=True))
        for value in (None, False, float("nan")):
            with self.assertRaises(Missing):
                world.rest_health(value, 100)

    def test_only_a_valid_sleep_fixture_can_exercise_the_listener(self):
        row = dict(beast=False, lover=15, spells=[], bonuses=[1, 2, 3])
        self.assertFalse(world.sleep_fixture(row))
        self.assertEqual(len(world.sleep_fixture(dict(row, beast=True, spells=["0:F"]))), 2)
        with self.assertRaises(Missing):
            world.sleep_fixture(dict(row, bonuses=[1, 0, 3]))

    def test_package_read_requires_placement_then_checks_both_inverse_answers(self):
        row = dict(ready=True, host=0, guests=[dict(distance=1100)], near=True, far=False)
        self.assertFalse(world.package_problems(row, "host"))
        self.assertEqual(len(world.package_problems(dict(row, near=False, far=True), "host")), 2)
        for change in (dict(ready=False), dict(guests=[]), dict(guests=[dict(distance=900)]),
                       dict(guests=[dict(distance=3000)]), dict(host=600), dict(near=1)):
            with self.subTest(change=change), self.assertRaises(Missing):
                world.package_problems(row | change, "host")

    def test_critters_need_a_whole_matching_round_after_four_seconds(self):
        host = {"A": 1, "B": 2}
        self.assertFalse(world.critters(dict(host=host, guest=dict(host, C=1))))
        row = dict(host=host, guest={"A": 1, "B": 2}, elapsed=4)
        self.assertFalse(world.critters(row, exact=True))
        self.assertTrue(world.critters(dict(row, elapsed=3.99), exact=True))
        self.assertEqual(len(world.critters(dict(row, guest={"A": 2, "C": 1}), exact=True)), 3)

    def test_wildlife_reports_both_identity_changes_and_the_missing_copy(self):
        host = {"7": dict(name="Fox", race=4), "8": dict(name="Rabbit", race=2)}
        self.assertFalse(world.wildlife(dict(host=host, guest=host)))
        self.assertEqual(len(world.wildlife(dict(host=host, guest={"7": host["8"]}))), 3)
        ctx = Mock()
        actor = dict(role="own", player=False, identity=dict(host["7"], temporary_base=True), mod=dict(session_id=7))
        ctx.game.return_value.read_status.return_value = {"world": {"41": actor}}
        self.assertEqual(events.wildlife(ctx, ""), {"7": host["7"]})
        actor["mod"]["session_id"] = -1
        with self.assertRaises(Inconclusive):
            events.wildlife(ctx, "")

    def test_a_lost_form_reply_is_not_a_collected_reference(self):
        ctx = Mock()
        ctx.game.return_value.rpc.side_effect = [dict(ok=True), dict(ok=False, error="no such form"), None]
        self.assertTrue(WorldActions.in_memory(ctx, "", 37))
        self.assertFalse(WorldActions.in_memory(ctx, "", 37))
        with self.assertRaises(Inconclusive):
            WorldActions.in_memory(ctx, "", 37)

    def test_explicit_empty_script_state_is_distinct_from_a_lost_or_refused_read(self):
        ctx = Mock()
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, state=""), dict(ok=False, state=""), None]
        self.assertEqual(WorldActions.stage_script_state(ctx, "", 37), "")
        for _ in range(2):
            with self.assertRaises(Inconclusive):
                WorldActions.stage_script_state(ctx, "", 37)

    def test_partial_script_samples_cannot_prove_absence(self):
        reply = dict(stacks=[dict(frames=["DragonActorSCRIPT.OnDeath"])], truncated=False)
        self.assertEqual(story.running_stacks(reply, "dragonactorscript."), ["DragonActorSCRIPT.OnDeath"])
        with self.assertRaises(Missing):
            story.running_stacks(dict(reply, truncated=True), "MQKillDragonScript.")
