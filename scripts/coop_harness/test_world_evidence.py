"""Exercise the shared rest controls and world probes without launching Skyrim."""
import json
import os
import unittest
from contextlib import nullcontext
from unittest.mock import MagicMock, Mock, call, patch

from . import common
from .actions.world import WorldActions
from .checks import Missing, names, story, world
from .checks.travel import BLESSING
from .common import HOME_CELL, INN, MENU_ACCEPT_KEY, MENU_RIGHT_KEY, WAIT_KEY
from .errors import GameCrash, Inconclusive, TestFailure as Failure
from .actions import blessings, rest
from .actions import kill_moves, objects, traps
from .reporting import Reporting
from .scenarios.combat import (
    kill_moves_every, names_in_every_case, scythes_hurt_both, spike_wall_hurts_both, warehouse_traps_hurt_both,
)
from .scenarios.items import sword_box_asks_client
from .scenarios.world import (
    guest_sleep_fires_host_script as shared_sleep, ring_turns_for_client, shared_wait_guest as shared_wait,
)
from .test_live_oracles import wait


COPY = 0xFF000042
MORNING = dict(day=1, month=0, year=202, raw_days=9, hour=2.5, days_passed=9.1)


class RestControls(unittest.TestCase):
    """Real slider and prompt handling under the scenarios, with one scripted clock for both games."""

    def setUp(self):
        self.ctx = ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.game.return_value.read_status.return_value = dict(
            player_id=1, session=dict(world_ready=True), player=dict(has_3d=True), menus=["HUD Menu"], kill_camera=False)
        ctx.shared_wait_menu.side_effect = lambda game: WorldActions.shared_wait_menu(ctx, game)
        ctx.begin_shared_wait.side_effect = lambda *args, **kw: WorldActions.begin_shared_wait(ctx, *args, **kw)
        ctx.game_state.side_effect = [dict(wait_hours=n) for n in (1, 2, 3, 4, 4, 4)] + [dict(pauses=0)] * 2
        ctx.player_snapshot.side_effect = [dict(values=dict(health=h)) for h in (95, 70, 94.5)]
        ctx.calendar.side_effect = [dict(hour=22.5), dict(raw_days=8), MORNING, MORNING, MORNING]

    def wait_past_midnight(self):
        self.timers = Mock()
        with patch.object(shared_wait, "blessed_players", return_value=nullcontext(self.timers)):
            shared_wait.run(self.ctx)

    def test_wait_moves_the_slider_once_per_change_and_confirms_once(self):
        ctx = self.ctx
        ctx.menu_var.side_effect = ["Wait how long?", False, True, "WAIT?", 1.0]
        self.wait_past_midnight()
        self.assertEqual(ctx.tap_key.call_args_list, [call("guest", WAIT_KEY)] +
                         [call("guest", MENU_RIGHT_KEY)] * 3 + [call("guest", MENU_ACCEPT_KEY)])
        self.assertEqual(ctx.game_state.call_count, 8)
        self.assertEqual(ctx.calendar.call_count, 5)
        self.assertEqual(ctx.player_snapshot.call_count, 3)
        self.timers.expect_still_between_hours.assert_called_once_with()
        self.timers.expect_aged_by_wait.assert_called_once_with(hours=4)
        self.assertEqual(ctx.cleanup_errors, [])
        for entry in ctx.observe.call_args_list:
            json.dumps(entry.kwargs)

    def test_a_wait_counted_twice_fails_before_the_blessings_are_judged(self):
        self.ctx.menu_var.side_effect = ["Wait how long?", True, "Wait how long?", True]
        twice = dict(MORNING, raw_days=9, hour=6.5)
        self.ctx.calendar.side_effect = [dict(hour=22.5), dict(raw_days=8), twice]
        with self.assertRaisesRegex(Failure, "host hour 6.5"):
            self.wait_past_midnight()
        self.timers.expect_aged_by_wait.assert_not_called()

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
        with self.assertRaisesRegex(Inconclusive, "owner"), rest.riverwood_inn(ctx):
            self.fail("no bed to use")
        ctx.console_on.assert_not_called()
        self.assertEqual(ctx.both_go.call_args_list, [call(INN), call(HOME_CELL)])

    def test_wrong_prompt_survives_cleanup_failure_and_zero_ownership_returns(self):
        ctx = self.ctx
        ctx.menu_var.side_effect = ["Rest?", True, "Wait how long?"]
        ctx.player_command.side_effect = [dict(owner=value) for value in (0, 7, 7, 0, 0)]
        ctx.both_go.side_effect = [None, OSError("return home")]
        with self.assertRaisesRegex(Failure, "guest.*rest.*Wait"), rest.riverwood_inn(ctx) as inn:
            inn.begin_sleep("host", hours=4)
        ctx.activate_on.assert_called_once_with("host", 0x5EDA7)
        self.assertEqual(ctx.console_on.call_args_list[-1], call("", "0005EDA7.setownership 00000000"))
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["return home"])

    def test_missing_damage_reading_never_counts_as_zero_health(self):
        ctx = self.ctx
        ctx.player_snapshot.side_effect = [dict(values=dict(health=90)), {}, {}, {}]
        with self.assertRaises(Inconclusive):
            self.wait_past_midnight()
        ctx.begin_shared_wait.assert_not_called()


class SharedSleep(unittest.TestCase):
    """The whole sleep scenario against a scripted quest that rests the players each sleep names."""

    def setUp(self):
        self.ctx = ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        self.spells = dict(host=["0:2", "0:F0"], guest=["0:F1"])
        self.rewards = dict(wait=(), sleep=("host", "guest"))
        self.truncated, self.owner, self.day, self.health = False, 0, 8, 95
        ctx.quest_running.return_value = True
        ctx.script_var.side_effect = lambda who, form, script, name: dict(
            CHScript=0x4B2D9, PlayerHasBeastBlood=False, pDoomLoverAbility=0xAB,
            Rested=1, WellRested=2, MarriageSleepAbility=3)[name]
        ctx.player_record.side_effect = lambda who: dict(spells=self.spells[who])
        ctx.console_on.side_effect = self.console
        ctx.player_command.side_effect = lambda who, request: dict(owner=self.owner)
        ctx.begin_shared_wait.side_effect = self.begin
        ctx.shared_wait_menu.return_value = False
        ctx.player_snapshot.side_effect = lambda who: dict(values=dict(health=self.health))
        ctx.calendar.side_effect = lambda who: dict(MORNING, raw_days=self.day, hour=self.hour)
        ctx.game.return_value.read_status.return_value = dict(
            player_id=1, session=dict(world_ready=True), player=dict(has_3d=True), menus=["HUD Menu"], kill_camera=False)
        ctx.game.return_value.rpc.side_effect = lambda request: dict(ok=True, stacks=[], truncated=self.truncated)

    def console(self, who, command):
        words = command.split()
        if words[0].endswith("spell"):
            change = list.append if words[0] == "player.addspell" else list.remove
            change(self.spells[who], f"0:{int(words[1], 16):X}")
        elif "setownership" in command:
            self.owner = int(words[1], 16)
        elif "damageav" in command:
            self.health -= 25
        elif "gamehour" in command:
            self.hour = 22.5

    def begin(self, who, hours, sleeping=False):
        for player in self.rewards["sleep" if sleeping else "wait"]:
            self.spells[player].append("0:1")
        if sleeping:
            self.day, self.hour, self.health = self.day + 1, 2.5, 95

    def test_only_sleeps_rest_both_players_and_their_own_bonuses_return(self):
        shared_sleep.run(self.ctx)
        self.assertEqual(self.ctx.begin_shared_wait.call_args_list, [
            call("guest", 1), call("guest", 4, sleeping=True), call("host", 4, sleeping=True)])
        self.assertEqual({who: sorted(spells) for who, spells in self.spells.items()},
                         dict(host=["0:2", "0:F0"], guest=["0:F1"]))
        self.assertEqual(self.owner, 0)
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_a_sleep_that_rests_only_the_host_fails(self):
        self.rewards["sleep"] = ("host",)
        with self.assertRaisesRegex(Failure, "guest has no rested bonus"):
            shared_sleep.run(self.ctx)
        self.assertEqual(self.ctx.begin_shared_wait.call_count, 2)

    def test_a_bonus_lost_when_the_host_script_finishes_is_not_a_reward(self):
        def finish(ctx, prefix):
            if "0:1" in self.spells["guest"]:
                self.spells["guest"].remove("0:1")
            return []

        with patch.object(rest, "script_frames", finish), self.assertRaisesRegex(Failure, "guest has no rested bonus"):
            shared_sleep.run(self.ctx)
        self.assertEqual(self.ctx.begin_shared_wait.call_count, 2)
        self.assertFalse(self.ctx.cleanup_errors)

    def test_a_wait_that_rests_either_player_fails_before_the_sleep(self):
        for who in ("host", "guest"):
            self.setUp()
            self.rewards["wait"] = (who,)
            with self.subTest(who=who), self.assertRaisesRegex(Failure, f"neither player is rested: {who}"):
                shared_sleep.run(self.ctx)
            self.ctx.begin_shared_wait.assert_called_once_with("guest", 1)
            self.assertEqual(self.ctx.cleanup_errors, [])

    def test_truncated_vm_cannot_prove_the_sleep_script_finished(self):
        self.truncated = True
        with self.assertRaisesRegex(Inconclusive, "truncated"):
            shared_sleep.run(self.ctx)
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_the_control_wait_cannot_grant_a_bonus_as_the_script_finishes(self):
        def finish(ctx, prefix):
            self.spells["guest"].append("0:1")
            return []

        with patch.object(rest, "script_frames", finish), self.assertRaisesRegex(Failure, "after the event: guest"):
            shared_sleep.run(self.ctx)
        self.ctx.begin_shared_wait.assert_called_once_with("guest", 1)
        self.assertFalse(self.ctx.cleanup_errors)

    def test_an_unreadable_guest_record_changes_nobody(self):
        self.spells["guest"] = None
        with self.assertRaisesRegex(Inconclusive, "guest.*spell list"):
            shared_sleep.run(self.ctx)
        self.ctx.console_on.assert_not_called()


def blessing_frame(clock, elapsed, *, hour=2, x=0, pauses=0, left=None):
    effect = dict(spell=BLESSING, flags=0, effect=1, elapsed=elapsed, duration=1440)
    return dict(game=dict(process_seconds=clock, pauses=pauses, sleep_seconds=left,
                          time=dict(raw_days=1, hour=hour, scale=20)),
                world={"20": dict(effects=[effect])}, player=dict(position=[x, 0, 0]))


class BlessingTimers(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        self.frames = dict(host=blessing_frame(200, 5), guest=blessing_frame(100, 8))
        self.ctx.game.side_effect = lambda who: Mock(read_status=lambda live: self.frames[who])
        self.timers = blessings.Blessings(self.ctx)

    def judge(self, host, guest, seconds, expect):
        with patch.object(blessings, "monotonic", side_effect=[0, seconds]):
            self.frames = dict(host=blessing_frame(200, 5), guest=blessing_frame(100, 8))
            self.timers.start_timing()
            self.frames = dict(host=host, guest=guest)
            expect()

    def test_both_blessings_must_age_with_play(self):
        host = blessing_frame(202, 7)
        self.judge(host, blessing_frame(102, 10), 2, self.timers.expect_aged_with_play)
        for clock, elapsed in ((100, 8), (102, 8), (0, 10)):
            with self.subTest(clock=clock, elapsed=elapsed), self.assertRaisesRegex(Failure, "guest"):
                self.judge(host, blessing_frame(clock, elapsed), 2, self.timers.expect_aged_with_play)

    def test_four_hours_age_both_once(self):
        def expect():
            self.timers.expect_aged_by_wait(hours=4)

        host = blessing_frame(920, 725, hour=6)
        self.judge(host, blessing_frame(820, 728, hour=6), 4, expect)
        for clock, elapsed in ((100, 8), (820, 8), (820, 1440 - 1), (460, 368)):
            with self.subTest(clock=clock, elapsed=elapsed), self.assertRaisesRegex(Failure, "guest"):
                self.judge(host, blessing_frame(clock, elapsed, hour=6), 4, expect)

    def test_the_walk_needs_distance_and_both_clocks(self):
        self.ctx.my_position.return_value = [0, 0, 0]
        self.timers.start_timing()
        self.frames = dict(host=blessing_frame(202, 7), guest=blessing_frame(102, 10, x=64))
        self.timers.guest_walks()
        self.frames["guest"] = blessing_frame(102, 10, x=20)
        with self.assertRaisesRegex(Failure, "walked 20.0"):
            self.timers.guest_walks()
        self.assertEqual(self.ctx.release.call_count, 2)

    def pause(self, *steps, at):
        steps = iter(steps)

        def poll(label, read, seconds, *, explain=None):
            for pair in steps:
                self.frames = pair
                if result := read():
                    return result
            raise Failure(f"{label} ({explain()})")

        self.ctx.wait_for = poll
        times = iter(at)
        with patch.object(blessings, "monotonic", side_effect=lambda: next(times)):
            self.timers.expect_still_between_hours()

    def test_only_one_step_of_the_wait_can_prove_stillness_or_drift(self):
        def step(clock, left):
            return dict(host=blessing_frame(clock, 5, pauses=1, left=left),
                        guest=blessing_frame(clock, 8, pauses=1, left=left))

        first, second = step(200, 7200), step(245, 6300)
        self.pause(first, second, second, at=[0, 1, 1.25])
        drift = dict(second, guest=blessing_frame(245, 8.25, pauses=1, left=6300))
        with self.assertRaisesRegex(Failure, "guest.*elapsed changed while paused"):
            self.pause(first, second, drift, at=[0, 1, 1.25])
        with self.assertRaisesRegex(Failure, "guest.*elapsed changed while paused"):
            self.pause(second, drift, second, at=[0, 0.05, 0.25])
        running = dict(second, guest=blessing_frame(245, 8))
        with self.assertRaises((Failure, Inconclusive)):
            self.pause(first, running, second, at=[0, 1])

    def test_a_lost_blessing_fails_and_an_unreadable_clock_is_a_gap(self):
        self.timers.start_timing()
        self.frames["guest"]["world"]["20"]["effects"] = []
        with self.assertRaisesRegex(Failure, "guest.*missing or expired") as failure:
            self.timers.expect_aged_with_play()
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.frames["guest"] = blessing_frame(None, 8)
        with self.assertRaises(Inconclusive):
            self.timers.expect_aged_with_play()

    def test_the_fixture_dispels_only_what_it_cast(self):
        with self.assertRaisesRegex(Inconclusive, "host.*still active"), blessings.blessed_players(self.ctx):
            self.fail("an older blessing would hide the new one")
        self.ctx.console_on.assert_not_called()
        for frame in self.frames.values():
            frame["kept"], frame["world"]["20"]["effects"] = frame["world"]["20"]["effects"], []

        def console(who, command):
            frame = self.frames[who]
            frame["world"]["20"]["effects"] = frame["kept"] if "cast" in command else []

        self.ctx.console_on.side_effect = console
        with blessings.blessed_players(self.ctx):
            pass
        self.assertEqual([entry.args for entry in self.ctx.console_on.call_args_list], [
            ("host", "player.cast FB99A player left"), ("guest", "player.cast FB99A player left"),
            ("guest", "player.dispel FB99A"), ("host", "player.dispel FB99A")])
        self.assertEqual(self.ctx.cleanup_errors, [])


class WorldReadings(unittest.TestCase):
    def test_matching_dates_cannot_hide_a_wrong_or_unreadable_guest_hour(self):
        rows = dict(host=MORNING, guest=dict(MORNING, hour=5))
        self.assertIn("guest hour 5", " ".join(world.same_morning(rows, 8)))
        rows["guest"].pop("hour")
        with self.assertRaisesRegex(Missing, "hour"):
            world.same_morning(rows, 8)
        rows["guest"]["year"] += 1
        self.assertIn("year host", " ".join(world.same_morning(rows, 8)))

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
        row = dict(beast=False, lover=15, spells=dict(host=[], guest=[]), bonuses=[1, 2, 3])
        self.assertFalse(world.sleep_fixture(row))
        self.assertEqual(len(world.sleep_fixture(dict(row, beast=True, spells=dict(host=["0:F"], guest=["0:F"])))), 3)
        for change in (dict(bonuses=[1, 0, 3]), dict(spells=dict(host=[]))):
            with self.assertRaises(Missing):
                world.sleep_fixture(row | change)

    def test_each_player_needs_its_own_bonus(self):
        self.assertFalse(world.rested(dict(host=["0:1"], guest=["0:2"])))
        self.assertEqual(len(world.rested(dict(host=[], guest=[]))), 2)
        none = dict(host=[], guest=[])
        self.assertTrue(world.bonuses(dict(host=[], guest=["0:1"]), none))
        for rows in (dict(host=[], guest=None), dict(host=[])):
            with self.assertRaisesRegex(Missing, "guest"):
                world.bonuses(rows, none)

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


def quiet(**extra):
    """The test doubles share one polling wait and keep cleanup errors apart from the result."""
    return Mock(wait_for=wait, failure=Failure, cleanup_errors=[], **extra)


class CairnDuo:
    """Rebel's Cairn. Activations move one sword between the guest's bag and the stone."""

    def __init__(self, fault=None):
        self.fault, self.bag, self.events = fault, {}, []
        self.inserted = False
        self.ctx = ctx = quiet()
        ctx.client_on_host.return_value = COPY
        ctx.door_state.side_effect = lambda who, ref: common.DOOR_OPEN if self.inserted else common.DOOR_CLOSED
        ctx.ref_enabled.side_effect = self.enabled
        ctx.item_count.side_effect = self.count
        ctx.console_on.side_effect = self.console
        ctx.activate_on.side_effect = self.activate
        ctx.player_command.side_effect = self.command
        ctx.worlds.side_effect = lambda live: (
            {"20": {}, str(COPY): dict(player=True, state=dict(hands=[0, 7]))}, {"20": dict(state=dict(hands=[0, 7]))})
        ctx.engine_events = Reporting.engine_events.__get__(ctx)

    def enabled(self, who, ref):
        if self.fault == "guest stone" and who == "guest":
            return ref == common.SWORD_BOX
        return (ref == common.SWORD_IN_STONE) == self.inserted

    def count(self, who, holder, item):
        assert holder == 0x14, "a player's copy is no inventory"
        if who == "host" and self.fault == "shared setup":
            return self.bag.get(item, 0)
        return self.bag.get(item, 0) if who == "guest" else int(self.fault == "host sword" and self.inserted)

    def console(self, who, line):
        assert who == "guest", line
        verb, item, count = line.split()
        self.bag[int(item, 16)] = self.bag.get(int(item, 16), 0) + (1 if verb.endswith("additem") else -1) * int(count)

    def activate(self, who, ref):
        self.inserted = ref == common.SWORD_BOX
        self.bag[common.RED_EAGLE_SWORD] = int(not self.inserted)
        item = common.HALLDIR_STAFF if self.fault == ("insertion" if self.inserted else "return") else 7
        self.events.append(dict(seq=len(self.events), kind="equip", actor=COPY, item=item))

    def command(self, who, request):
        if request["cmd"] == "guest_item_count":
            return {} if self.fault == "no record" else dict(count=self.bag.get(request["item"], 0))
        return dict(events=self.events[request["since"]:], next=len(self.events), truncated=self.fault == "truncated")


class ScriptedObjects(unittest.TestCase):
    def test_a_sword_given_to_the_host_during_setup_cannot_open_the_door(self):
        duo = CairnDuo("shared setup")
        with self.assertRaisesRegex(Inconclusive, "host.*no sword appeared"):
            sword_box_asks_client.run(duo.ctx)
        duo.ctx.activate_on.assert_not_called()
        self.assertFalse(duo.ctx.cleanup_errors)

    def test_the_sword_moves_once_each_way_and_the_bag_is_restored(self):
        duo = CairnDuo()
        sword_box_asks_client.run(duo.ctx)
        self.assertEqual(duo.ctx.activate_on.call_args_list,
                         [call("guest", common.SWORD_BOX), call("guest", common.SWORD_IN_STONE)])
        self.assertEqual(set(duo.bag.values()), {0})
        self.assertEqual(duo.ctx.cleanup_errors, [])
        duo.ctx.both_go.assert_called_with(HOME_CELL)

    def test_a_staff_in_the_copys_hand_for_one_event_fails_either_step(self):
        for fault in ("insertion", "return"):
            duo = CairnDuo(fault)
            with self.subTest(fault=fault), self.assertRaisesRegex(Failure, "equipped staff") as caught:
                sword_box_asks_client.run(duo.ctx)
            self.assertNotIsInstance(caught.exception, Inconclusive)
            self.assertEqual(duo.ctx.activate_on.call_count, 1 if fault == "insertion" else 2)
            self.assertEqual(set(duo.bag.values()), {0})

    def test_wrong_scenery_or_a_second_sword_fails_and_lost_readings_are_inconclusive(self):
        for fault, message in (("guest stone", "guest.*sword enabled"), ("host sword", "no sword appeared")):
            with self.subTest(fault=fault), self.assertRaisesRegex(Failure, message) as caught:
                sword_box_asks_client.run(CairnDuo(fault).ctx)
            self.assertNotIsInstance(caught.exception, Inconclusive)
        for fault in ("no record", "truncated"):
            with self.subTest(fault=fault), self.assertRaises(Inconclusive):
                sword_box_asks_client.run(CairnDuo(fault).ctx)

    BURN = dict(target=0x14, effect=common.SOLJUND_FIRE_DAMAGE)

    def statue(self, *, hits=((COPY,),), guest_state="", effects=(BURN,), late_host=False, truncated=False):
        ctx = quiet()
        ctx.client_on_host.return_value = COPY
        ctx.game.side_effect = lambda who: Mock(rpc=Mock(return_value=dict(
            ok=True, state="polling" if who == "host" else guest_state)))
        def events(who, since=0, *, strict=False):
            if not since:
                return [], 5
            self.assertTrue(strict)
            if who == "guest":
                return [dict(kind="magic_effect_apply", **effect) for effect in effects], 5 + len(effects)
            if truncated:
                raise Inconclusive("truncated statue events")
            targets = [COPY, 0x14] if late_host else [COPY]
            return [dict(kind="hit", target=target, source=common.SOLJUND_FIRE) for target in targets], 5 + len(targets)

        ctx.engine_events.side_effect = events
        ctx.fire_hits.side_effect = [set(row) for row in hits] + [set(hits[-1])] * 3
        with objects.fire_statue(ctx) as statue:
            scythes_hurt_both.statue_burns_only_the_guest(statue)
        return ctx

    def test_the_statue_burns_the_guest_and_never_the_host(self):
        ctx = self.statue(hits=((), (COPY,)))
        ctx.press.assert_called_once_with("guest", "forward")
        ctx.release.assert_called_once_with("guest", "forward")
        ctx.fire_hits.assert_called_with(5)
        for change, message in ((dict(hits=((0x14, COPY),)), "host player"), (dict(late_host=True), "host player"),
                                (dict(guest_state="Polling"), "polling"),
                                (dict(effects=(dict(self.BURN, target=COPY),)), "no effect")):
            with self.subTest(change=change), self.assertRaisesRegex(Failure, message) as caught:
                self.statue(**change)
            self.assertNotIsInstance(caught.exception, Inconclusive)
        for change in (dict(guest_state=None), dict(effects=(dict(effect=1),)), dict(truncated=True)):
            with self.subTest(change=change), self.assertRaises(Inconclusive):
                self.statue(**change)

    def test_an_incomplete_hit_cannot_hide_a_statue_hit_on_the_host(self):
        hit = dict(kind="hit", source=common.SOLJUND_FIRE)
        with self.assertRaisesRegex(Missing, "target"):
            world.statue_history([hit, dict(hit, target=COPY)], common.SOLJUND_FIRE, COPY)
        problems = world.statue_history([hit, dict(hit, target=0x14)], common.SOLJUND_FIRE, COPY)
        self.assertIn("statue hit the host player", problems)

    def ring(self, *, guest_follows=True, guest_script="", rejoin_pose=True, frozen=False):
        """The host's script turns the ring. A guest in the session shows it, and gets its pose on joining."""
        state = dict(host=1, guest=1, joined=True)
        script = dict(guest=guest_script)
        ctx = quiet()

        def turn(*_):
            state["host"] = state["host"] % 3 + 1
            if state["joined"] and guest_follows:
                state["guest"] = state["host"]

        def rejoin():
            state.update(joined=True, guest=state["host"] if rejoin_pose else state["guest"])
            if script["guest"] == "":  # the host's image brings its ring script's state (20261217-142600)
                script["guest"] = f"Position0{state['host']}"

        def reference(who, ids):
            at = 1 if frozen else state[who]
            return {ids[0]: dict(id=ids[0], base=42, graph={"position": at}, pose={
                "Ring": dict(position=[0, 0, 0], rotate=[at, 0, 0, 0, 1, 0, 0, 0, at])})}

        ctx.activate_on.side_effect = ctx.console_on.side_effect = turn
        ctx.disconnect_client.side_effect = lambda: state.update(joined=False)
        ctx.rejoin_client.side_effect = rejoin
        ctx.world_state.side_effect = reference
        ctx.game.side_effect = lambda who: Mock(rpc=Mock(return_value=dict(
            ok=True, state=f"Position0{state['host']}" if who == "host" else script["guest"])))
        return ctx, state

    def test_three_turns_and_a_turn_missed_while_away_show_alike_and_are_turned_back(self):
        ctx, state = self.ring()
        ring_turns_for_client.run(ctx)
        ring = next(iter(common.CLAW_RINGS))
        self.assertEqual(ctx.activate_on.call_args_list, [call("guest", ring)] * 3)
        self.assertEqual(ctx.console_on.call_args_list, [call("host", f"{ring:X}.activate player")] * 3)
        self.assertEqual(state["host"], 1)
        self.assertEqual(ctx.cleanup_errors, [])

    def test_a_still_guest_ring_its_own_script_or_a_stale_rejoin_fails(self):
        for change, message, turns in ((dict(guest_follows=False), "graph|turned", 1),
                                       (dict(frozen=True), "did not turn", 1),
                                       (dict(guest_script="position02"), "script stayed idle", 1),
                                       (dict(rejoin_pose=False), "graph|turned", 3)):
            ctx, state = self.ring(**change)
            with self.subTest(change=change), self.assertRaisesRegex(Failure, message) as caught:
                ring_turns_for_client.run(ctx)
            self.assertNotIsInstance(caught.exception, Inconclusive)
            self.assertEqual(ctx.activate_on.call_count, turns)
            self.assertEqual(state["host"], 1)
        ctx, _ = self.ring(guest_script=None)
        with self.assertRaises(Inconclusive):
            ring_turns_for_client.run(ctx)

    def test_after_a_rejoin_the_guest_s_ring_script_holds_the_host_s_state(self):
        # 20261217-142600: "position03" after the rejoin was the host's image, not a run of the guest's script.
        ctx, state = self.ring()
        ring_turns_for_client.run(ctx)
        # Equal but wrong: both scripts still "" or both at an earlier turn, while the host turned to position03.
        for both in ("", "position01"):
            ctx, state = self.ring()
            normal, rejoined = ctx.game.side_effect, []

            def rejoin():
                state.update(joined=True, guest=state["host"])
                rejoined.append(True)

            ctx.rejoin_client.side_effect = rejoin
            ctx.game.side_effect = lambda who: (Mock(rpc=Mock(return_value=dict(ok=True, state=both))) if rejoined
                                                else normal(who))
            with self.subTest(both=both), self.assertRaisesRegex(Failure, "holds the host's last turn"):
                ring_turns_for_client.run(ctx)

    def test_failed_host_turn_does_not_leave_the_guest_offline(self):
        ctx, state = self.ring()
        ctx.console_on.side_effect = Failure("cannot turn the ring")
        with self.assertRaisesRegex(Failure, "cannot turn the ring"):
            ring_turns_for_client.run(ctx)
        self.assertTrue(state["joined"])
        self.assertEqual(ctx.cleanup_errors, [])


class TrapRounds(unittest.TestCase):
    """The scenarios with `trap_round` scripted. test_collision_evidence covers that measurement."""

    def test_hits_during_placement_count_only_after_the_action_that_fires_the_trap(self):
        for plate in (None, traps.BLADES.trigger):
            with self.subTest(plate=plate), patch.object(traps, "time") as clock:
                clock.monotonic.side_effect = [0, 1, 7]
                ctx = quiet()
                health = 100

                def place(game, *args):
                    nonlocal health
                    health -= 10

                ctx.put_player.side_effect = place
                ctx.player_health.side_effect = lambda who: health
                ctx.engine_events.return_value = ([], 0)
                ctx.actor_place.return_value = dict(position=[0, 0, 0])
                result = traps.trap_round(ctx, "client", (1, 2, 3), 0, plate, None, None, None, 60, 6)
                self.assertEqual(result["before"], 90 if plate else 100)
                self.assertEqual(result["hits"], [10])

    def armed_warehouse(self, **moved):
        rocks = {
            0x7996F: [4991, -2668, 134], 0x79970: [5114, -2537, 143], 0x79971: [5185, -2510, 122],
            0x79972: [5199, -2607, 133], 0x79973: [5164, -2455, 129], 0x79974: [5087, -2459, 132],
            0x79975: [5044, -2635, 141], 0x79977: [4993, -2615, 133], 0x79978: [5112, -2626, 136],
            0x79979: [5031, -2578, 136], 0x7997A: [5231, -2487, 129],
            0x7997E: [5054, -3021, 143], 0x7997F: [5050, -3100, 143], 0x79980: [5064, -3040, 203],
            0x79981: [5125, -3054, 158], 0x79982: [5108, -3105, 208], 0x79983: [5043, -3082, 255],
            0x79984: [5070, -3062, 292], 0x79985: [5074, -3019, 272],
        }
        for ref, pos in moved.items():
            rocks[int(ref, 16)] = pos
        large = {0x79970, 0x7997F, 0x79980}
        return {**{ref: dict(base=0x79923 if ref in large else 0x79922, position_3d=pos)
                   for ref, pos in rocks.items()}, 0x1: dict(base=0x2)}

    def play(self, scenario, miss=(), *, world_state=None):
        ctx = quiet()
        if callable(world_state):
            ctx.world_state.side_effect = world_state
        else:
            ctx.world_state.return_value = self.armed_warehouse() if world_state is None else world_state
        rounds = []

        def measure(ctx, game, at, gap, holder_at, use, pull, walk_on, within, seconds):
            rounds.append(dict(victim="guest" if game else "host", holder=holder_at, use=use, pull=pull, walk=walk_on))
            n = len(rounds)
            watch = [] if miss == "unread" else [100 if n in miss else 60]
            return dict(before=100, actions=[], watch=watch)

        with patch.object(traps, "trap_round", side_effect=measure), patch.object(traps, "time"):
            try:
                scenario(ctx)
            finally:
                self.assertEqual(ctx.cleanup_errors, [])
                ctx.unstage.assert_called()
                healths = [c.args for c in ctx.console_on.call_args_list if "healrate" in c.args[1]]
                for game in ("", "client"):
                    lines = [line for who, line in healths if who == game]
                    self.assertEqual(lines[::2], ["player.modav healrate -0.7"] * (len(lines) // 2))
                    self.assertEqual(lines[1::2], ["player.modav healrate 0.7"] * (len(lines) // 2))
        return ctx, rounds

    def test_a_rocks_round_says_where_the_rocks_lay_before_and_after(self):
        with patch.object(traps, "sample") as kept:
            self.play(warehouse_traps_hurt_both.run)
        parts = {c.args[1]: c.args[2].get("parts") for c in kept.call_args_list}
        lying = {f"{ref:X}": row["position_3d"] for ref, row in self.armed_warehouse().items() if ref != 0x1}
        self.assertEqual([v for k, v in parts.items() if "falling rocks" in k], [dict(before=lying, after=lying)] * 2)
        self.assertEqual([v for k, v in parts.items() if "falling rocks" not in k and v], [])

    def test_spent_rocks_reload_once_and_play_armed(self):
        reloads = 0
        spent = self.armed_warehouse(**{"7997E": [5016, -3095, -103], "79981": [5265, -2893, -99]})
        armed = self.armed_warehouse()

        def state(game):
            return spent if game == "" and reloads == 0 else armed

        ctx = quiet()
        ctx.world_state.side_effect = state

        def on_retry(save):
            nonlocal reloads
            reloads += 1

        ctx.retry.side_effect = on_retry
        rounds = []

        def measure(ctx, game, at, gap, holder_at, use, pull, walk_on, within, seconds):
            rounds.append(dict(victim="guest" if game else "host", at=at, reload=reloads))
            return dict(before=100, actions=[], watch=[60])

        with patch.object(traps, "trap_round", side_effect=measure), patch.object(traps, "time"):
            warehouse_traps_hurt_both.run(ctx)
        self.assertEqual(ctx.retry.call_args_list, [call(common.BASELINE_SAVE)])
        self.assertEqual(ctx.scene.call_args_list, [call(at="coc WarehouseTraps")] * 2)
        self.assertEqual(len(rounds), 10)
        self.assertEqual(rounds[2], dict(victim="host", at=traps.ROCKS.at["host"], reload=1))

    def test_spent_rocks_reload_twice_then_play_armed(self):
        reloads = 0
        spent = self.armed_warehouse(**{"7997E": [5016, -3095, -103]})
        armed = self.armed_warehouse()
        ctx = quiet()
        ctx.world_state.side_effect = lambda game: spent if game == "" and reloads < 2 else armed

        def on_retry(save):
            nonlocal reloads
            reloads += 1

        ctx.retry.side_effect = on_retry
        rounds = []
        with patch.object(traps, "trap_round",
                          side_effect=lambda *a: (rounds.append(a[1]), dict(before=100, actions=[], watch=[60]))[1]), \
                patch.object(traps, "time"):
            warehouse_traps_hurt_both.run(ctx)
        self.assertEqual(ctx.retry.call_args_list, [call(common.BASELINE_SAVE)] * 2)
        self.assertEqual(ctx.scene.call_args_list, [call(at="coc WarehouseTraps")] * 3)
        self.assertEqual(len(rounds), 10)

    def test_spent_rocks_reload_at_most_twice_then_inconclusive(self):
        spent = self.armed_warehouse(**{"7997E": [5016, -3095, -103]})
        armed = self.armed_warehouse()
        ctx = quiet()
        ctx.world_state.side_effect = lambda game: spent if game == "" else armed
        rounds = []
        with self.assertRaisesRegex(Inconclusive, r"host.*falling rocks.*spent.*7997E.*5016.*-3095.*-103"), \
                patch.object(traps, "trap_round",
                             side_effect=lambda *a: (rounds.append(a[1]), dict(before=100, actions=[], watch=[60]))[1]), \
                patch.object(traps, "time"):
            warehouse_traps_hurt_both.run(ctx)
        self.assertEqual(ctx.retry.call_args_list, [call(common.BASELINE_SAVE)] * 2)
        self.assertEqual(ctx.scene.call_args_list, [call(at="coc WarehouseTraps")] * 3)
        self.assertEqual(rounds, ["client", "client"])

    def test_armed_rocks_that_miss_still_fail_naming_armed(self):
        with self.assertRaisesRegex(Failure, r"host.*falling rocks.*armed trap missed rounds \[1\]") as caught:
            self.play(warehouse_traps_hurt_both.run, miss=(3,))
        self.assertNotIsInstance(caught.exception, Inconclusive)

    def test_armed_check_reports_fallen_and_missing_parts(self):
        hanging = {0x7997E: (5054, -3021, 143), 0x79981: (5125, -3054, 158)}
        self.assertEqual(traps.traps.armed({"7997E": [5054, -3021, 140], "79981": [5125, -3054, 158]}, hanging), [])
        problems = traps.traps.armed({"7997E": [5016, -3095, -103]}, hanging)
        self.assertEqual(len(problems), 2)
        self.assertIn("7997E at [5016, -3095, -103]", problems[0])
        self.assertIn("79981 missing", problems[1])
        with self.assertRaises(Missing):
            traps.traps.armed({"7997E": [5054, -3021]}, {0x7997E: (5054, -3021, 143)})

    def test_the_wall_hurts_each_player_four_times_with_the_host_sent_far_first(self):
        ctx, rounds = self.play(spike_wall_hurts_both.run)
        self.assertEqual([row["victim"] for row in rounds], ["guest"] * 4 + ["host"] * 4)
        self.assertEqual(ctx.put_player.call_args_list[0], call("", traps.BARROW_ENTRY))
        self.assertNotIn(call("", traps.SPIKE_WALL.away["host"]), ctx.put_player.call_args_list[:9])

    def test_one_spared_round_of_the_wall_fails_at_once(self):
        with self.assertRaisesRegex(Failure, "guest.*spike wall.*missed") as caught:
            self.play(spike_wall_hurts_both.run, miss=(2,))
        self.assertNotIsInstance(caught.exception, Inconclusive)
        with self.assertRaises(Inconclusive):
            self.play(spike_wall_hurts_both.run, miss="unread")

    def barrow(self, part, trap):
        def scenario(ctx):
            with traps.bleak_falls_barrow(ctx) as barrow:
                part(getattr(barrow, trap))
        return scenario

    def test_the_holder_is_the_other_player_and_stands_on_the_trigger(self):
        part = self.barrow(scythes_hurt_both.one_holds_the_trigger_and_the_other_is_hurt, "blades")
        ctx, rounds = self.play(part)
        self.assertEqual([row["victim"] for row in rounds], ["host", "host", "guest", "guest"])
        self.assertEqual({row["holder"] for row in rounds}, {traps.BLADES.trigger})
        self.assertIn(call("client", traps.BLADES.away["guest"]), ctx.put_player.call_args_list[:2])

    def test_random_darts_need_one_hit_in_three_pulls_of_each_player(self):
        part = self.barrow(scythes_hurt_both.darts_hit_whoever_pulls_the_lever, "darts")
        _, rounds = self.play(part, miss=(1, 3, 4, 5))
        self.assertEqual([(row["use"], row["pull"]) for row in rounds], [(traps.DARTS.trigger, None)] * 6)
        with self.assertRaisesRegex(Failure, r"host.*missed rounds \[1, 2, 3\]"):
            self.play(part, miss=(4, 5, 6))

    def test_the_combined_rounds_keep_both_directions_before_the_statue(self):
        statue = Mock()
        with patch.object(scythes_hurt_both, "fire_statue", return_value=nullcontext(statue)):
            _, rounds = self.play(scythes_hurt_both.run)
        self.assertEqual([row["victim"] for row in rounds],
                         ["host"] * 2 + ["guest"] * 2 + ["guest"] * 3 + ["host"] * 3 + ["guest"] * 2 + ["host"] * 2)
        self.assertEqual([row["holder"] for row in rounds[-4:]], [traps.FLAME_JETS.trigger] * 4)
        statue.expect_guest_burns.assert_called_once_with()

    def test_every_warehouse_trap_catches_its_player_once_per_load(self):
        _, rounds = self.play(warehouse_traps_hurt_both.run)
        self.assertEqual([row["victim"] for row in rounds],
                         ["guest", "guest", "host", "guest", "host", "guest", "guest", "guest", "host", "host"])
        self.assertEqual([row["walk"] for row in rounds if row["walk"]], ["2464D"] + ["FDA6B"] * 4)
        self.assertEqual([row["pull"] for row in rounds if row["pull"]], ["78EE0"])

    def test_the_mages_ai_is_toggled_back_after_a_failed_burn(self):
        def scenario(ctx):
            with traps.morvunskar(ctx) as fort:
                scythes_hurt_both.one_holds_the_trigger_and_the_other_is_hurt(fort.flame_jets)
            self.fail("the missed burn passed")

        commands = []
        with self.assertRaisesRegex(Failure, "flame jets"), patch.object(traps, "trap_round", return_value=dict(
                before=100, actions=[], watch=[99.8])), patch.object(traps, "time"):
            ctx = quiet()
            ctx.console_on.side_effect = lambda who, line: commands.append(line)
            scenario(ctx)
        self.assertEqual(commands.count("tcai"), 2)
        self.assertEqual(commands[-1], "tcai")


class Names(unittest.TestCase):
    def names(self, called="Prisoner", **changes):
        row = dict(
            host=dict(character="Rin", roster=[called], party_panel=[called], other_copy=called),
            guest=dict(character=called, roster=["Rin"], party_panel=["Rin"], other_copy="Rin"),
            npcs={"0001A66E": ["Petra", "Petra"]})
        return row | changes

    def context(self):
        ctx = quiet()
        shown = dict(name="Prisoner")
        down = iter([True, False])
        ctx.party_names.side_effect = lambda: self.names(shown["name"])
        ctx.player_record.side_effect = lambda who: dict(name=shown["name"])
        ctx.finishes_race_menu.side_effect = lambda what, name: shown.update(name=name)
        ctx.race_panel.return_value = 0
        ctx.menus.return_value = {"HUD Menu"}
        ctx.takes_input.return_value = True
        ctx.death_state.side_effect = lambda who: dict(down=next(down))
        ctx.game_state.return_value = dict(online=True)
        ctx.load_order_file.return_value.read_bytes.return_value = b"*order"
        return ctx, shown

    def test_every_change_is_compared_and_the_guests_game_starts_over_with_its_plugins(self):
        ctx, _ = self.context()
        names_in_every_case.run(ctx)
        ctx.go_far.assert_called_once_with("", "coc WhiterunBanneredMare")
        ctx.arrives_with_party.assert_called_once_with("client", 3000)
        ctx.disconnect_client.assert_called_once_with()
        ctx.menus.assert_called_once_with("guest", required=True)
        ctx.finishes_race_menu.assert_called_once_with(what="names the character again", name="Björn")
        ctx.host_loads_party.assert_called_once_with(quick=False)
        ctx.restart_client.assert_called_once_with(b"*order", dropped=True)
        self.assertEqual(ctx.rejoin_client.call_count, 2)
        self.assertEqual(ctx.cleanup_errors, [])

    def test_a_guest_already_named_bjorn_must_actually_change_names(self):
        ctx, shown = self.context()
        shown["name"] = "Björn"
        names_in_every_case.run(ctx)
        self.assertEqual(shown["name"], "Björk")

    def test_an_unchanged_or_misdecoded_name_stops_the_save(self):
        for result in ("Prisoner", "Björn".encode().decode("latin1")):
            with self.subTest(result=result):
                ctx, shown = self.context()
                ctx.finishes_race_menu.side_effect = lambda what, name: shown.update(name=result)
                with self.assertRaisesRegex(Failure, "Björn"):
                    names_in_every_case.run(ctx)
                ctx.finishes_race_menu.assert_called_once_with(what="names the character again", name="Björn")
                ctx.host_loads_party.assert_not_called()
                ctx.restart_client.assert_called_once()

    def test_a_load_that_brings_the_old_name_back_fails_even_though_both_games_agree(self):
        ctx, shown = self.context()
        ctx.host_loads_party.side_effect = lambda quick: shown.update(name="Prisoner")
        with self.assertRaisesRegex(Failure, "guest's character Prisoner, expected Björn") as caught:
            names_in_every_case.run(ctx)
        self.assertNotIsInstance(caught.exception, Inconclusive)
        ctx.restart_client.assert_called_once()

    def test_wrong_copies_panels_and_aliases_are_named_and_a_missing_copy_is_a_gap(self):
        self.assertEqual(names.agree(self.names(), panels=("host", "guest"), guest="Prisoner"), [])
        faded = self.names(guest=dict(character="Prisoner", roster=["Rin"], party_panel=[], other_copy="Rin"))
        self.assertEqual(names.agree(faded, panels=("host",)), [])
        self.assertIn("party panel", names.agree(faded, panels=("guest",))[0])
        self.assertEqual(names.npc_named(self.names(), 0x1A66E, "Petra"), [])
        self.assertTrue(names.npc_named(self.names(npcs={"0001A66E": ["Petra", "Hulda"]}), 0x1A66E, "Petra"))
        self.assertTrue(names.npc_named(self.names(npcs={"0001A66E": ["Hulda", "Hulda"]}), 0x1A66E, "Petra"))
        with self.assertRaisesRegex(Missing, "no copy"):
            names.npc_named(self.names(npcs={}), 0x1A66E, "Petra")


class KillMoves(unittest.TestCase):
    ROWS = [dict(victim="wolf", base="1", weapon="sword", behind=False, perks=[], events=["slash"]),
            dict(victim="bandit", base="2", weapon="sword", behind=True, perks=[], events=["stab", "throw"]),
            dict(victim="bandit", base="2", weapon="dual swords", behind=False, perks=[], events=["cross"])]

    def play(self, swings, clocks=(1, 0.2), guest_clocks=(1, 0.2), down=(), dead=(), swing=kill_moves_every.run, **selection):
        """`swings` are the reports or errors the attacker's swings get, in order. One player swings in each launch."""
        ctx = self.ctx = quiet()
        ctx.kill_move_on.side_effect = [dict(action=swing, problems=[]) if isinstance(swing, str) else swing
                                        for swing in swings]
        downs, deads = iter(down), iter(dead)
        ctx.death_state.side_effect = lambda game: dict(down=next(downs, False))
        ctx.player_snapshot.side_effect = lambda game: dict(state=dict(dead=next(deads, False)))
        trace = MagicMock()
        trace.entries = [dict(game=game, kind="game", state=dict(time=time)) for game, times in
                         (("", clocks), ("client", guest_clocks)) for time in times]
        trace.__exit__.return_value = False
        with patch.dict(os.environ, selection, clear=True), patch.object(kill_moves, "AnimTrace", return_value=trace), \
                patch.object(kill_moves, "KILL_MOVE_TABLE", self.ROWS):
            swing(ctx)
        return ctx

    def test_a_selected_victim_only_swings_the_requested_rows(self):
        ctx = self.play(["slash"], swing=kill_moves_every.host_swings, KILL_MOVES_VICTIMS="wolf")
        ctx.kill_move_on.assert_called_once_with(attacker="", base="1", behind=False,
                                                weapon=kill_moves.KILL_MOVE_WEAPONS["sword"], perks=[], healthy=False)
        with self.assertRaisesRegex(Inconclusive, "unknown kill move victims"):
            self.play([], KILL_MOVES_VICTIMS="wolf,missing")

    def test_a_victim_a_wound_would_change_keeps_its_health(self):
        rows = [dict(self.ROWS[0], victim=victim, events=[victim]) for victim in ("draugr", "giant", "hagraven", "spriggan", "wolf")]
        with patch.object(KillMoves, "ROWS", rows):
            ctx = self.play([row["victim"] for row in rows])
        self.assertEqual([c.kwargs["healthy"] for c in ctx.kill_move_on.call_args_list], [True] * 4 + [False])

    def test_each_player_swings_until_every_move_played(self):
        for swing, attacker in ((kill_moves_every.run, "client"), (kill_moves_every.host_swings, "")):
            ctx = self.play(["stab", "stab", "throw", "slash"], swing=swing)
            self.assertEqual([c.kwargs["attacker"] for c in ctx.kill_move_on.call_args_list], [attacker] * 4)
            self.assertEqual(ctx.kill_move_on.call_args_list[0].kwargs["base"], "2")
            self.assertEqual(ctx.cleanup_errors, [])
            ctx.unstage.assert_called_once_with()

    def test_the_hosts_swings_are_a_required_launch_of_the_same_scenario(self):
        host, = kill_moves_every.ROUNDS
        self.assertEqual((host.run, host.fixture), (kill_moves_every.host_swings, kill_moves_every.FIXTURE))

    def test_one_verdict_names_every_wrong_move(self):
        bad = dict(action="throw", problems=["stood 0.90s after the blow"])
        with self.assertRaises(Failure) as caught:
            self.play(["stab", bad, Failure("the wolf never stood still")])
        self.assertNotIsInstance(caught.exception, Inconclusive)
        for text in ("[guest] bandit, sword from behind, throw: stood 0.90s",
                     "[guest] wolf, sword, no kill move: the wolf never stood still", "[guest] wolf, sword: no kill move"):
            self.assertIn(text, str(caught.exception))

    def test_a_swing_the_game_did_not_pick_is_swung_again(self):
        # kill-moves-every 20261221-165910: three one-move rows ended after one swing without a kill move.
        no_move = dict(action=None, problems=[])
        self.play(["stab", "throw", no_move, "slash"])
        wolf = [c for c in self.ctx.kill_move_on.call_args_list if c.kwargs["base"] == "1"]
        self.assertEqual(len(wolf), 2)
        with self.assertRaisesRegex(Failure, f"wolf, sword: no kill move in {kill_moves.TRIES} swings"):
            self.play(["stab", "throw"] + [no_move] * kill_moves.TRIES)

    def test_a_move_never_picked_is_a_failure_and_a_lost_row_is_a_gap(self):
        with self.assertRaisesRegex(Failure, "never picked throw") as caught:
            self.play(["stab"] * 2 * kill_moves.TRIES + ["slash"])
        self.assertNotIsInstance(caught.exception, Inconclusive)
        with self.assertRaisesRegex(Inconclusive, "wolf, sword: cut short"):
            self.play(["stab", "throw", Inconclusive("no pose")])

    def test_a_kill_cam_slows_both_clocks_as_much(self):
        with self.assertRaisesRegex(Failure, "slowest clock 0.2 on the host, 1 on the guest") as caught:
            self.play(["stab", "throw", "slash"], guest_clocks=(1,))
        self.assertNotIsInstance(caught.exception, Inconclusive)
        self.play(["stab", "throw", "slash"], guest_clocks=(1, 0.25))
        with self.assertRaisesRegex(Inconclusive, "no kill cam"):
            self.play(["stab", "throw", "slash"], clocks=(1,), guest_clocks=(1,))
        for clocks in ((), (1, None, 0.2), (False, 0.2), (1, float("nan"), 0.2)):
            with self.subTest(clocks=clocks), self.assertRaisesRegex(Inconclusive, "guest clock unreadable"):
                self.play(["stab", "throw", "slash"], guest_clocks=clocks)

    def test_a_crash_ends_the_table(self):
        with self.assertRaises(GameCrash):
            self.play([GameCrash("host crashed")])

    def test_both_players_are_healed_before_each_swing_and_nothing_else(self):
        ctx = self.play(["stab", "throw", "slash"])
        self.assertEqual(ctx.console_on.call_args_list,
                         [call(game, "player.restoreav health 10000") for game in ("", "client")] * 3)
        ctx.god_mode.assert_not_called()

    def test_a_dead_player_fails_and_ends_the_table_with_the_rest_named(self):
        on_host, on_guest = (False, False, True, False), (False, False, False, True)
        # The screen comes after the death, so the body's own state counts as well.
        for who, seen in (("guest", dict(down=on_guest)), ("host", dict(down=on_host)),
                          ("guest", dict(dead=on_guest)), ("host", dict(dead=on_host))):
            with self.subTest(who=who, seen=seen), self.assertRaises(Failure) as caught:
                self.play(["stab", "throw", "slash"], **seen)
            self.assertNotIsInstance(caught.exception, Inconclusive)
            self.ctx.kill_move_on.assert_called_once()
            self.assertEqual(self.ctx.console_on.call_count, 2)  # nobody is healed after a death
            for text in (f"the {who} died", "[guest] bandit, sword from behind: cut short before ['throw']",
                         "[guest] wolf, sword: cut short before ['slash']"):
                self.assertIn(text, str(caught.exception))

    def test_a_player_dead_after_the_last_swing_still_fails(self):
        with self.assertRaisesRegex(Failure, "the guest died"):
            self.play(["stab", "throw", "slash"], dead=[False] * 7 + [True])

    def test_two_swings_that_cannot_be_staged_end_the_table_and_keep_earlier_failures(self):
        lost = Inconclusive("could not stage 1")
        bad = dict(action="stab", problems=["stood 0.90s after the blow"])
        with self.assertRaises(Failure) as caught:
            self.play([bad, lost, lost, "slash"])
        self.assertNotIsInstance(caught.exception, Inconclusive)
        self.assertEqual(self.ctx.kill_move_on.call_count, 3)
        for text in ("stood 0.90s", "could not stage 1", "two swings in a row could not be staged",
                     "[guest] wolf, sword: cut short before ['slash']"):
            self.assertIn(text, str(caught.exception))

    def test_a_pair_that_could_not_be_measured_does_not_count_as_staging(self):
        unmeasured = Inconclusive("no pose")
        unmeasured.action = "stab"
        with self.assertRaises(Inconclusive) as caught:
            self.play([unmeasured, unmeasured])
        self.assertEqual(self.ctx.kill_move_on.call_count, 2)
        self.assertNotIn("in a row", str(caught.exception))

    def test_an_unreadable_death_ends_the_table_and_keeps_an_earlier_failure(self):
        bad = dict(action="stab", problems=["stood 0.90s after the blow"])
        for seen in (dict(dead=(False, False, False, None)), dict(down=(False, False, None, False))):
            with self.subTest(seen=seen):
                with self.assertRaisesRegex(Failure, "stood 0.90s") as caught:
                    self.play([bad, "throw", "slash"], **seen)
                self.assertNotIsInstance(caught.exception, Inconclusive)
                self.assertIn("unreadable death", str(caught.exception))
                with self.assertRaisesRegex(Inconclusive, "unreadable death"):
                    self.play(["stab", "throw", "slash"], **seen)
                self.assertEqual(self.ctx.console_on.call_count, 2)
