"""Replay travel checkpoints and journey transitions on native-shaped readings."""
import unittest
from unittest.mock import call, patch

from .actions import travel as actions
from .checks import Missing, travel
from .common import DO_NOTHING_PACKAGE, FIREBOLT, GOLD, RIGHT_HAND, SURFACE_PACKAGE
from .errors import Inconclusive, TestFailure
from .scenarios import journeys
from .scenarios import travel as trips
from .test_actor_clock import sample as clocks
from .test_join_evidence import offline


def frame(cell, copies):
    return dict(player=dict(cell=cell, position=[0, 0, 0]),
                actors={str(form): dict(has_3d=True, other_player=True, actual=[1, 2, 3]) for form in copies})


class Arrivals(unittest.TestCase):
    def test_arrival_judges_both_views_from_one_read_each_and_keeps_every_difference(self):
        ctx = offline()
        ctx.game.return_value.read_status.side_effect = [frame(10, []), frame(20, [])] * 3
        with self.assertRaisesRegex(TestFailure, "host in cell.*host.*guest") as err:
            actions.TravelActions.players_together(ctx, "at the inn")
        self.assertNotIsInstance(err.exception, Inconclusive)
        self.assertEqual(ctx.game.return_value.read_status.call_count, 6)
        last = ctx.samples[-1]
        self.assertEqual(last["differences"], travel.together(last["row"]))
        ctx.game.return_value.read_status.side_effect = [frame(None, [3]), frame(None, [4])] * 3
        with self.assertRaises(Inconclusive):
            actions.TravelActions.players_together(ctx, "at the inn")
        ctx.game.return_value.read_status.side_effect = [frame(10, [3]), frame(10, [4])]
        actions.TravelActions.players_together(ctx, "at the inn")

    def test_both_door_distances_camera_wrap_and_strict_view_limits(self):
        at = dict(position=[0, 300, 400], target=[0, 0, 0])
        self.assertFalse(travel.at_door(dict(host=at, guest=at), 500))
        far = dict(at, position=[1, 300, 400])
        self.assertEqual(len(travel.at_door(dict(host=far, guest=far), 500)), 2)
        host = dict(state=0, yaw=359, pitch=0, position=[0, 0, 0])
        self.assertFalse(travel.same_view(dict(host=host, guest=dict(host, yaw=0))))
        guest = dict(state=1, yaw=1, pitch=2, position=[9, 12, 0])
        self.assertEqual(len(travel.same_view(dict(host=host, guest=guest))), 4)

    def test_moveto_must_reach_the_npc_and_a_transient_replacement_is_fatal(self):
        ctx = offline()
        ctx.spawn_host_npc.return_value = 40, 17, 42
        ctx.other_player.return_value = 41
        start = frame(10, [41])
        start["actors"]["42"] = dict(actual=[500, 0, 0], session_id=17)
        arrived = dict(start, player=dict(position=[500, 0, 0], cell=10))
        lost = dict(arrived, actors={"41": start["actors"]["41"], "43": start["actors"]["42"]})
        moved_npc = dict(start, actors={**start["actors"], "42": dict(actual=[0, 0, 0], session_id=17)})
        ctx.game.return_value.read_status.side_effect = [start, moved_npc, arrived, lost, arrived]
        with self.assertRaisesRegex(TestFailure, "npc copy"):
            trips.scenario_teleport_keeps_copies(ctx)
        ctx.console_on.assert_called_once_with("client", "player.moveto 0000002A")
        self.assertEqual(ctx.game.return_value.read_status.call_count, 4)
        self.assertEqual(ctx.samples[0]["row"]["position"], [0, 0, 0])
        self.assertEqual(ctx.samples[1]["polls"], 2)

    def test_collision_must_return_even_if_the_next_sample_would_be_clear(self):
        ctx = offline()
        ctx.other_player.return_value = 41
        positions = [dict(player=dict(position=[x, 0, 0]), actors={"41": dict(actual=[0, 0, 0])})
                     for x in (75, 29, 125)]
        ctx.game.return_value.read_status.side_effect = positions
        with self.assertRaisesRegex(TestFailure, "walked through"):
            actions.walk_back(ctx, 41)
        ctx.release.assert_called_once_with("client", "forward")
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        ctx.game.return_value.read_status.side_effect = [positions[0], positions[2]]
        actions.walk_back(ctx, 41)
        self.assertEqual(ctx.samples[-1]["row"]["closest"], 75)

    def test_drawn_walk_limit_and_first_slide_survive_clean_later_windows(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = {}
        walker = dict(travelled=100, feet=35, frames=10, hidden_frames=4)
        slip = dict(walker, feet=34)
        replies = [dict(ok=True, actors={"10": steps}) for steps in (slip, walker, walker, walker)]
        ctx.game.return_value.rpc.side_effect = replies
        ctx.player_copy.side_effect = [30, 40]
        with patch.object(actions, "time") as clock:
            clock.monotonic.side_effect = [0, 2, 12]
            with self.assertRaisesRegex(TestFailure, "feet 34"):
                actions.watch_walks(ctx, "Riverwood", {})
        self.assertEqual(ctx.face.call_args_list, [call("", 30), call("client", 40)])
        self.assertEqual([key.args[:2] for key in ctx.hold_key.call_args_list],
                         [("client", "w"), ("client", "s"), ("", "w")])
        self.assertEqual(travel.gait(ctx.samples[1]["row"], 100, .35), (100, {}))
        with patch.object(trips, "watch_walks"):
            ctx.unwatched.return_value = ["guest saw no drawn walk"]
            with self.assertRaisesRegex(Inconclusive, "guest saw no drawn walk"):
                trips.scenario_actors_walk_after_arrival(ctx)

    def test_copy_race_uses_sweep_after_the_new_cell_window_and_stops_both_watchers_on_failure(self):
        ctx = offline()
        ctx._raced.return_value = {"42": dict(player=True, cell_changes=1, cell_frames=60)}
        ctx.races.return_value = dict(host=[dict(id="2A", copy=True, sweep=2, warps=1,
                                                 race=[dict(frame=9, step=7)])], client=[])
        with self.assertRaisesRegex(TestFailure, "copy 2A raced 2"):
            actions.TravelActions.expect_no_copy_races(ctx, 4, 1)
        self.assertFalse(travel.races(ctx.samples[-1]["row"], 2))
        ctx._raced.return_value = {}
        with self.assertRaisesRegex(TestFailure, "60 frames"):
            actions.TravelActions.expect_no_copy_races(ctx, 4, 1)
        self.assertEqual(ctx._raced.call_args_list[-2:], [call("", stop=True), call("client", stop=True)])


class ClockAndWater(unittest.TestCase):
    def test_walk_timer_keeps_all_differences_and_uses_the_same_guest_frame_for_motion(self):
        ctx = offline()
        effect = dict(spell=travel.BLESSING, flags=0, effect=1, elapsed=2, duration=180)
        live = dict(game=dict(process_seconds=5, time=dict(raw_days=1, hour=2, scale=20)),
                    world={"20": dict(effects=[effect])})
        ctx.game.return_value.read_status.side_effect = [live, dict(live, player=dict(position=[64, 0, 0]))]
        pair, at = trips._timers(ctx, walking=True)
        self.assertEqual(at, [64, 0, 0])
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        summary, issues = travel.timer_deltas(pair, pair, 1)
        self.assertIn("host clock", summary)
        self.assertEqual(len(issues), 2)
        with self.assertRaises(Missing):
            travel.timer(dict(live, game=dict(live["game"], process_seconds=float("nan"))))
        self.assertTrue(travel.advanced(dict(hour=0.24), 23.75, wrap=True))
        self.assertFalse(travel.advanced(dict(hour=0.25), 23.75, wrap=True))

    def test_missing_pause_measurement_resets_the_interval_and_only_a_same_step_can_prove_drift(self):
        ctx = offline()
        first = clocks(1, 20, 2, 30, 3)
        drift = clocks(1, 21, 3, 31, 4)
        with patch.object(trips, "_timers", side_effect=[first, Inconclusive("busy"), drift]), patch.object(trips, "time") as clock:
            clock.monotonic.side_effect = [0, 1]
            with self.assertRaisesRegex(TestFailure, "0.2 seconds"):
                trips._check_pause(ctx)
        self.assertEqual(len(travel.paused(dict(before=first, after=drift))), 4)
        with patch.object(trips, "_timers", side_effect=[first, first]), patch.object(trips, "time") as clock:
            clock.monotonic.side_effect = [0, 0.25]
            trips._check_pause(ctx)

    def test_missing_water_cannot_prove_the_swimmer_left_and_cleanup_cannot_hide_it(self):
        ctx = offline()
        ctx.water.side_effect = [dict(swimming=True), dict(swimming=True), {}, {}, {}]
        ctx.game.return_value.read_status.return_value = frame(10, [41])
        ctx.other_player.return_value = 41
        ctx.both_go.side_effect = [None, OSError("home failed")]
        with self.assertRaisesRegex(Inconclusive, "swimming"):
            trips.scenario_copy_leaves_water_with_owner(ctx)
        self.assertEqual([str(error) for error in ctx.cleanup_errors], ["home failed"])
        self.assertEqual(ctx.console_on.call_args_list[-2:], [call("", "tcai"), call("", "player.stopcombatalarmonactor")])

    def test_a_single_gasp_uses_max_duration_then_waits_for_both_queues_and_replays_health_and_package(self):
        ctx = offline()
        ctx.water.return_value = dict(head_under=True)
        quiet = dict(seconds=0, callback=-1, sound=-1, duration_ms=0)
        gasp = dict(seconds=1, callback=-1, sound=9, duration_ms=444)

        def swimmer(form, voice, under=False):
            water = dict(head_under=under, seconds_under=6 if under else 0)
            actor = dict(values=dict(health=100), mod=dict(water=water, voice=voice, package_type=DO_NOTHING_PACKAGE))
            return dict(world={"20": {}, str(form): actor})

        ctx.game.return_value.read_status.side_effect = [
            swimmer(20, quiet, True), swimmer(41, quiet, True),
            swimmer(20, dict(gasp, duration_ms=0)), swimmer(41, dict(gasp, sound=99)),
            swimmer(20, gasp), swimmer(41, dict(quiet, callback=3, sound=99)),
            swimmer(20, quiet), swimmer(41, quiet)]
        actions._dive(ctx, "client", "", 41, "guest")
        self.assertEqual(ctx.game.return_value.read_status.call_count, 8)
        self.assertEqual(ctx.press.call_count, 2)
        self.assertEqual(ctx.release.call_count, 2)
        final = ctx.samples[-1]["row"]
        self.assertFalse(travel.dive(final, DO_NOTHING_PACKAGE, SURFACE_PACKAGE))
        final["seen"].update(packages=[DO_NOTHING_PACKAGE, SURFACE_PACKAGE], healths=[95, 100])
        final["seen"]["lines"]["copy"].append(dict(sound=100, duration_ms=444))
        self.assertEqual(len(travel.dive(final, DO_NOTHING_PACKAGE, SURFACE_PACKAGE)), 3)
        final["owner"]["water"] = {}
        with self.assertRaises(Missing):
            travel.surfaced(final)


class JourneyEvidence(unittest.TestCase):
    def test_first_character_rejoin_cannot_lose_a_spell_on_just_one_screen(self):
        ctx = offline()
        made = dict(name="Ana", race=3, weight=35.5, female=True)
        ctx.player_snapshot.return_value = dict(identity=made)
        ctx.game.return_value.read_status.return_value = dict(actors={"41": dict(identity=made)})
        ctx.item_count.return_value = 1
        ctx.has_spell.side_effect = [True, False, False, True, True, True, True, True]
        with patch.object(journeys, "base_view", return_value={}), self.assertRaisesRegex(TestFailure, "host 12FCD.*guest 12FCC"):
            journeys._assert_same_character(ctx, 41, made)
        self.assertEqual(ctx.has_spell.call_count, 8)
        self.assertTrue(travel.kept(dict(present=True, items={}), "abc", item="0:10", count=1))
        self.assertFalse(travel.kept(dict(present=True, items={"0:10": 1}), "abc", item="0:10", count=1))

    def test_plate_requires_down_then_up_and_guest_state_is_judged_once(self):
        ctx = offline()
        ctx.plate_state.side_effect = ["waiting", "waiting", "intrigger", "waiting", "intrigger"]
        with self.assertRaisesRegex(TestFailure, "intrigger"):
            journeys._cross_plate(ctx)
        self.assertEqual(ctx.plate_state.call_count, 5)
        ctx.release.assert_called_once_with("client", "forward")
        ctx.plate_state.side_effect = ["waiting", "waiting", "intrigger", "waiting", "waiting"]
        journeys._cross_plate(ctx)
        ctx.players_together.assert_called_once()

    def test_hit_observes_the_wolfs_flag_against_its_attacker_and_never_repeats_a_cast_to_get_health(self):
        ctx = offline()
        ctx.host_npc_health.return_value = 10
        ctx.host_world.return_value = dict(state=dict(dead=False), values=dict(health=10))
        rpc = ctx.game.return_value.rpc
        rpc.return_value = dict(ok=True, in_kill_move=True)
        journeys._strike_until_down(ctx, "", "melee", 42, 42, 20)
        rpc.assert_called_once_with(dict(cmd="kill_move_check", attacker=42, victim=20))
        ctx.attack.assert_called_once_with("")
        with self.assertRaisesRegex(TestFailure, "health"):
            journeys._strike_until_down(ctx, "client", "spell", 43, 42, 41)
        ctx.cast_spell.assert_called_once_with("client", 43, FIREBOLT)
        rpc.assert_called_with(dict(cmd="kill_move_check", attacker=42, victim=41))
        ctx.host_world.return_value = dict(state=dict(dead=True), values=dict(health=0))
        journeys._strike_until_down(ctx, "client", "spell", 43, 42, 41)
        self.assertEqual(rpc.call_count, 4)
        with self.assertRaises(Missing):
            travel.action_finished(dict(missing=[], values=dict(IsCastingRight=False), casters=[]), RIGHT_HAND)

    def test_purchase_needs_real_loot_and_checks_every_item_on_both_characters(self):
        ctx = offline()
        ctx.carried_gold.return_value = {"host player": 50, "client copy": 50, "client player": 40, "host copy": 40}
        ctx.container_items.return_value = {GOLD: 40, 12: 1, 18: 3}
        ctx.client_on_host.return_value = 41
        ctx.item_count.side_effect = [0, 1, 1, 3]
        paid = journeys._account_for_purchase(ctx, {"": 50, "client": 55}, {"": {18: 1}, "client": {18: 2}})
        self.assertEqual(paid, {"": 50, "client": 40})
        self.assertEqual(ctx.item_count.call_count, 4)
        ctx.container_items.return_value = {GOLD: 40}
        with self.assertRaisesRegex(TestFailure, "no item"):
            journeys._account_for_purchase(ctx, {"": 50, "client": 55}, {"": {}, "client": {}})

    def test_reload_rejects_same_world_and_checks_payload_on_the_exact_joined_reading(self):
        ctx = offline()
        first = dict(world=3, outcome="joined", payload_bytes=2, from_store=True)
        joined = dict(first, world=4)
        ctx.join_status.side_effect = [dict(timings=t) for t in (first, joined, joined, dict(joined, payload_bytes=0))]
        with patch.object(journeys, "_save"), self.assertRaisesRegex(TestFailure, "payload_bytes"):
            journeys._load_earlier(ctx, [], "Chosen")
        self.assertEqual(ctx.join_status.call_count, 3)
        ctx.console_on.assert_called_once_with("", "load Chosen")
        self.assertTrue(travel.reload_timing(dict(first, payload_bytes=0), first, joined=True))
        ctx.join_status.side_effect = [dict(timings=t) for t in (first, joined, dict(joined, payload_bytes=0))]
        with patch.object(journeys, "_save"):
            journeys._load_earlier(ctx, [], "Chosen")
