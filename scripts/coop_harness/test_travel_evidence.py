"""Replay travel checkpoints and journey transitions on native-shaped readings."""
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from contextlib import ExitStack, nullcontext
from unittest.mock import call, create_autospec, patch

from .actions import dungeon, first_session, journeys, routes, town_visit, travel as actions
from .checks import Missing, followers, join, travel
from .actions.chest import Chest, ChestMenu
from .actions.theft import Arrest
from .common import DO_NOTHING_PACKAGE, FIREBOLT, GOLD, RIGHT_HAND, SURFACE_PACKAGE, SWEETROLL
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios.combat import journey_dungeon_trip
from .scenarios.dialogue import journey_town_visit
from .scenarios.movement import journey_first_session
from .scenarios.world import party_fast_travels, party_quick_travel, party_stacks_on_arrival, party_uses_door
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

    def test_a_trip_that_never_arrives_names_the_hud_refusal(self):
        # journey-dungeon-trip 20261219-171123: the host's fasttravel ran and it stayed in the river cell for 60 s.
        ctx = offline()
        ctx.player_cell.return_value = 38579
        ctx.hud_messages.return_value = ["old", "You cannot fast travel when enemies are nearby."]
        with self.assertRaisesRegex(TestFailure, "still in cell.*last HUD messages: \\['old', 'You cannot fast travel"):
            actions.arrival(ctx, "", 38579, "arrived somewhere new", 1)
        ctx.hud_messages.side_effect = Inconclusive("no HUD message list")
        with self.assertRaisesRegex(TestFailure, "last HUD messages: unreadable"):
            actions.arrival(ctx, "", 38579, "arrived somewhere new", 1)
        ctx.player_cell.return_value = 207591
        actions.arrival(ctx, "", 38579, "arrived somewhere new", 1)

    def test_a_refused_hud_read_keeps_the_trip_s_own_failure_and_a_crash_asks_nothing(self):
        # Review of c99d5ad0d: hud_messages raising TestFailure (player_command without an answer) replaced both.
        ctx = offline()
        ctx.player_cell.return_value = 38579
        ctx.hud_messages.side_effect = TestFailure("hud_messages refused")
        with self.assertRaises(Inconclusive) as setup:  # a setup timeout stays inconclusive
            actions.arrival(ctx, "", 38579, "arrived somewhere new", 1, setup=True)
        self.assertRegex(str(setup.exception), "arrived somewhere new.*HUD messages: unreadable \\(hud_messages refused")
        with self.assertRaises(TestFailure) as failed:
            actions.arrival(ctx, "", 38579, "arrived somewhere new", 1)
        self.assertNotRegex(str(failed.exception), "^hud_messages refused")
        self.assertIn("still in cell", str(failed.exception))
        timed_out = TestFailure("Timed out after 1s: [host] arrived somewhere new")
        timed_out.checkpoint, timed_out.phase = "[host] arrived somewhere new", "action"

        def times_out(*args, **kwargs):
            raise timed_out
        polls, ctx.wait_for = ctx.wait_for, times_out
        with self.assertRaises(TestFailure) as kept:
            actions.arrival(ctx, "", 38579, "arrived somewhere new", 1)
        ctx.wait_for = polls
        self.assertIs(kept.exception, timed_out)
        self.assertEqual((kept.exception.checkpoint, kept.exception.phase), ("[host] arrived somewhere new", "action"))
        ctx.hud_messages.reset_mock()
        ctx.player_cell.side_effect = GameCrash("game exited")
        with self.assertRaises(GameCrash) as crashed:
            actions.arrival(ctx, "", 38579, "arrived somewhere new", 1)
        self.assertEqual(str(crashed.exception), "game exited")
        ctx.hud_messages.assert_not_called()

    def test_both_door_distances_camera_wrap_and_strict_view_limits(self):
        at = dict(position=[0, 300, 400], target=[0, 0, 0])
        self.assertFalse(travel.at_door(dict(host=at, guest=at), 500))
        far = dict(at, position=[1, 300, 400])
        self.assertEqual(len(travel.at_door(dict(host=far, guest=far), 500)), 2)
        host = dict(state=0, yaw=359, pitch=0, position=[0, 0, 0])
        self.assertFalse(travel.same_view(dict(host=host, guest=dict(host, yaw=0))))
        guest = dict(state=1, yaw=1, pitch=2, position=[9, 12, 0])
        self.assertEqual(len(travel.same_view(dict(host=host, guest=guest))), 4)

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

    def test_a_copy_race_lists_the_frames_no_player_saw(self):
        ctx = offline()
        ctx._raced.return_value = {"42": dict(player=True, cell_changes=1, cell_frames=60)}
        ctx.races.return_value = dict(host=[dict(id="2A", copy=True, sweep=2, warps=1, hidden=1,
                                                 race=[dict(frame=8, step=84, hidden=True), dict(frame=9, step=40)])],
                                      client=[])
        with self.assertRaisesRegex(TestFailure, "'frame': 8, 'step': 84, 'hidden': True"):
            actions.TravelActions.expect_no_copy_races(ctx, 4, 1)


    def test_a_copy_race_names_the_owner_s_latest_sample(self):
        # Frodnar's copy jumped 43 units and back (20261220-233928): was that the owner's place?
        ctx = offline()
        ctx._raced.return_value = {"42": dict(player=True, cell_changes=1, cell_frames=60)}
        latest = dict(tick=5, position=[23093.5, -44654.6, -9.7], grounded=True)
        ctx.races.return_value = dict(host=[], client=[dict(id="1348B", copy=True, sweep=2, warps=1,
                                                            race=[dict(frame=110, step=42.9, latest=latest,
                                                                       root=[1, 2, 3], camera=6370.5, seen=True,
                                                                       other=1)])])
        with self.assertRaisesRegex(TestFailure, r"'latest': \{'tick': 5, 'position': \[23093.5"):
            actions.TravelActions.expect_no_copy_races(ctx, 4, 1)
        # And what the player saw: the drawn root, its distance from the camera and whether it was in view.
        frame = ctx.samples[-1]["row"]["client"][0]["race"][0]
        self.assertEqual({k: frame[k] for k in ("root", "camera", "seen")}, dict(root=[1, 2, 3], camera=6370.5, seen=True))
        self.assertNotIn("other", frame)

class Landing(unittest.TestCase):
    def test_a_follower_landing_may_nudge_the_guest_but_not_throw_it(self):
        # Lydia's landing moved the guest 21.1 (20261220-044811) and 30.4 units (055114): out of her capsule.
        self.assertFalse(followers.shoved(dict(guest=21.1, host=0.0)))
        self.assertFalse(followers.shoved(dict(guest=50.0, host=30.4)))
        self.assertEqual(followers.shoved(dict(guest=51.0, host=80.5)),
                         ["[guest] follower shoved the guest 51.0 units off its spot, over 50",
                          "[host] follower shoved the guest 80.5 units off its spot, over 50"])
        with self.assertRaises(Missing):
            followers.shoved(dict(guest=None))


class Water(unittest.TestCase):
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


def stand_in(feature, **opened):
    """A feature that takes only its real steps with their real arguments. Opened parts are stand-ins too."""
    made = create_autospec(feature, instance=True)
    for name, part in opened.items():
        getattr(made, name).return_value = nullcontext(part)
    return made


def steps(feature):
    return [name for name, _, _ in feature.method_calls]


class Stories(unittest.TestCase):
    def play(self, scenario, **openers):
        with patch.multiple(scenario, **{name: lambda *a, _made=made, **kw: nullcontext(_made) for name, made in openers.items()}):
            scenario.run(offline())

    def test_travel_stories_have_each_player_lead(self):
        for scenario in (party_fast_travels, party_uses_door, party_quick_travel):
            trip = stand_in(routes.PartyTrip, host_stalled=None, expect_guest_leads_once=None)
            self.play(scenario, party_trip=trip)
            if scenario is party_fast_travels:
                self.assertEqual(trip.fast_travel_to_riverwood.call_args_list, [call("host"), call("guest")])
                # The river's predators fight a player on arrival, and the map refuses the party's trip for that.
                self.assertEqual(trip.go_to.call_args_list, [call("Chillfurrow Farm", "cow Tamriel 6 -3")] * 2)
                self.assertEqual(steps(trip)[:4], ["go_to", "fast_travel_to_riverwood", "expect_shown_on_arrival",
                                                   "expect_hours_pass"])
                self.assertEqual(trip.expect_shown_on_arrival.call_args_list, [call("host"), call("guest")])
                self.assertEqual(steps(trip)[-1], "expect_equal_hours")
            elif scenario is party_uses_door:
                self.assertEqual(trip.leave_inn.call_args_list, [call("host"), call("guest")])
                self.assertEqual(trip.expect_same_view.call_count, 3)
                self.assertEqual(steps(trip)[-2:], ["script_moves_guest_to_inn_door", "expect_both_at_inn_door"])
            else:
                self.assertEqual(steps(trip), ["guest_takes_the_door_out", "host_stalled", "expect_guest_outside",
                                               "guest_goes_back_in", "expect_together_in_inn", "expect_party_stays"])

    def test_a_way_out_begins_with_the_loading_menu_or_the_next_cell(self):
        self.assertTrue(travel.leaving(dict(menus=["HUD Menu"], cell=10), 10))
        self.assertEqual(travel.leaving(dict(menus=["Loading Menu"], cell=10), 10), [])
        self.assertEqual(travel.leaving(dict(menus=["HUD Menu"], cell=11), 10), [])

    def test_lydia_lands_after_both_players_have_shared_a_spot(self):
        lydia = stand_in(routes.Follower)
        trip = stand_in(routes.PartyTrip, lydia_follows_host=lydia)
        self.play(party_stacks_on_arrival, party_trip=trip)
        self.assertEqual(trip.expect_host_blocks_guest.call_count, 2)
        self.assertEqual(steps(lydia), ["expect_arrived", "guest_goes_in_first", "expect_lands_on_guest_without_shoving"])

    def test_first_session_takes_the_roll_before_it_returns(self):
        menu, friend = stand_in(ChestMenu), stand_in(first_session.NewFriend)
        chest = stand_in(Chest, open=menu)
        friend.bags.return_value = bags = create_autospec(journeys.Bags, instance=True)
        self.play(journey_first_session, new_friend=friend, shared_chest=chest)
        bags.expect_gained.assert_called_once_with(SWEETROLL, guest=1, host=0)
        order = steps(friend)
        self.assertLess(order.index("takes_one_sweet_roll"), order.index("rejoins_as_kept_character"))
        self.assertLess(order.index("host_moves_away"), order.index("rejoins_as_kept_character"))
        self.assertEqual(friend.expect_on_hosts_spot.call_count, 2)

    def test_dungeon_loot_goes_to_the_guest_alone(self):
        wolf = stand_in(dungeon.DungeonWolf)
        trip = stand_in(dungeon.DungeonTrip, wolf=wolf)
        trip.wolf.side_effect = lambda **kw: nullcontext(wolf)
        trip.fill_chest.return_value = 62
        trip.bags.return_value = bags = create_autospec(journeys.Bags, instance=True)
        self.play(journey_dungeon_trip, dungeon_trip=trip)
        self.assertEqual(trip.go_to.call_args_list[0], call("Chillfurrow Farm", "cow Tamriel 6 -3"))
        self.assertEqual(bags.expect_gained.call_args_list, [
            call(SWEETROLL, guest=2, host=0), call(SWEETROLL, guest=2, host=0), call(GOLD, guest=62, host=0)])
        self.assertEqual(wolf.expect_kill_credited.call_count, 2)

    def test_town_splits_the_charged_fine_before_the_reload(self):
        visit, guard = stand_in(town_visit.TownVisit), stand_in(Arrest)
        guard.expect_party_charged.return_value, guard.snapshot_purses.return_value = 25, {"": 500, "client": 500}
        self.play(journey_town_visit, town_visit=visit, guards_chest=guard)
        guard.expect_fine_split.assert_called_once_with({"": 500, "client": 500}, 25)
        visit.host_loads.assert_called_once_with(visit.host_saves.return_value)
        self.assertEqual(steps(visit)[-1], "expect_restored")


def clock(day, hour):
    return dict(raw_days=day, hour=hour)


class PartyTrips(unittest.TestCase):
    def trip(self):
        ctx = offline()
        return ctx, routes.PartyTrip(ctx)

    def test_each_leader_travels_and_only_the_other_is_followed(self):
        ctx, trip = self.trip()
        ctx.player_cell.side_effect = dict(host=10, guest=11).get
        ctx.travel.side_effect = lambda who, move, before: move()
        trip.leave_inn("guest")
        ctx.travel.assert_called_once()
        self.assertEqual(ctx.travel.call_args.args[::2], ("guest", 11))
        ctx.activate_on.assert_called_once_with("guest", routes.INN_DOOR_INSIDE)
        ctx.follows.assert_called_once_with("host", 10)
        ctx.players_together.assert_called_once()
        ctx.player_cell.side_effect = lambda who: None
        with self.assertRaises(Inconclusive):
            trip.leave_inn("host")
        ctx.travel.assert_called_once()

    def test_a_player_shows_only_after_its_own_game_arrives_and_within_a_second_of_both(self):
        def journal(arrived, shown, copy=(0, 0, 0)):
            # An arrival in the starting cell is no arrival.
            return [dict(kind="arrived", cell=1, ms=0, position=[500, 500, 0]),
                    dict(kind="arrived", cell=2, ms=arrived, position=[0, 0, 0]),
                    dict(kind="copy_shown", actor=5, ms=shown, position=list(copy))]
        start = dict(host=1, guest=1)
        # The guest's game arrives a second before the host's: it shows the host just after the host's game arrives.
        self.assertEqual(travel.shown_on_arrival(dict(host=journal(1200, 1250), guest=journal(200, 1300)), start), [])
        # The old deadline: the guest shows the host while the host's game still loads.
        self.assertEqual(travel.shown_on_arrival(dict(host=journal(1200, 1250), guest=journal(200, 1150)), start),
                         ["[guest] showed the host 50 ms before the host's own game arrived"])
        late = travel.shown_on_arrival(dict(host=journal(1200, 2201, copy=(17, 0, 0)), guest=journal(200, 1300)), start)
        self.assertEqual(late, ["[host] showed the guest 1001 ms after both arrived, limit 1000",
                                "[host] showed the guest 17 units from where it stands, limit 16"])
        missing = dict(host=journal(1200, 1250)[:2], guest=journal(200, 1300)[1:])
        self.assertEqual(travel.shown_on_arrival(missing, start), ["[host] does not show the other player"])
        self.assertEqual(travel.shown_on_arrival(dict(host=[], guest=journal(200, 1300)), start),
                         ["[host] has not arrived", "[host] does not show the other player"])

    def test_the_arrival_journal_is_read_from_its_cursor_and_refused_once_it_lost_entries(self):
        ctx = offline()
        journal = [dict(seq=n, kind="arrived") for n in (4, 5, 6)]
        ctx.game.return_value.read_status.return_value = dict(arrivals=journal)
        self.assertEqual(actions.arrivals_cursor(ctx, ""), 7)
        self.assertEqual(actions.arrivals_since(ctx, "", 5), journal[1:])
        self.assertEqual(actions.arrivals_since(ctx, "", 4), journal)
        with self.assertRaisesRegex(Inconclusive, "lost entries 3 to 3"):
            actions.arrivals_since(ctx, "", 3)
        ctx.game.return_value.read_status.return_value = dict(arrivals=[])
        self.assertEqual(actions.arrivals_cursor(ctx, ""), 0)
        ctx.game.return_value.read_status.return_value = {}
        with self.assertRaises(Inconclusive):
            actions.arrivals_cursor(ctx, "")

    def test_trip_hours_cross_midnight_and_count_once_for_either_leader(self):
        self.assertFalse(travel.advanced(clock(3, 0.3), clock(2, 23.8)))
        self.assertTrue(travel.advanced(clock(3, 0.2), clock(2, 23.8)))
        with self.assertRaises(Missing):
            travel.advanced(dict(hour=1), clock(2, 23))
        host = dict(before=clock(1, 10), after=clock(1, 10.8))
        self.assertFalse(travel.equal_trips(dict(host=host, guest=dict(before=clock(1, 23.8), after=clock(2, 0.7)))))
        twice = dict(before=clock(1, 10.8), after=clock(1, 12.4))
        self.assertEqual(travel.equal_trips(dict(host=host, guest=twice)), ["host's trip took 0.80 h, guest's 1.60 h"])
        with self.assertRaises(Missing):
            travel.equal_trips(dict(host=host, guest=dict(before=clock(1, 1), after={})))

    def test_fast_travel_needs_both_clocks_on_the_later_hour(self):
        ctx, trip = self.trip()
        trip.trips["host"] = dict(before=clock(1, 10))
        ctx.calendar.return_value = clock(1, 11)
        late = dict(host=clock(1, 11), guest=clock(1, 10))
        with patch.object(routes, "calendars", return_value=late), \
                patch.object(routes.world, "calendar_problems", return_value=[]), \
                self.assertRaisesRegex(TestFailure, "guest hour 10"):
            trip.expect_hours_pass("host")

    def test_a_late_trip_out_of_the_inn_fails_at_its_first_sample(self):
        ctx, trip = self.trip()
        trip.inn = 10
        ctx.player_cell.side_effect = [10, 10, 10, 20]
        with patch.object(routes, "time") as time:
            time.monotonic.return_value = 0
            with self.assertRaisesRegex(TestFailure, "guest"):
                trip.expect_party_stays(5)
        self.assertEqual(ctx.player_cell.call_count, 4)

    def test_door_trip_rejects_a_replay_on_the_host(self):
        def window(activations):
            return [dict(kind="activate", by=by, object=routes.INN_DOOR_INSIDE) for by in activations]

        only_guest = dict(host=[], guest=window([0x14]))
        self.assertFalse(routes.door_events(only_guest, routes.INN_DOOR_INSIDE))
        self.assertTrue(routes.door_events(dict(only_guest, host=window([0x14])), routes.INN_DOOR_INSIDE))
        self.assertTrue(routes.door_events(dict(only_guest, guest=[]), routes.INN_DOOR_INSIDE))


class FirstSession(unittest.TestCase):
    def test_returning_guest_must_stand_on_the_host_and_not_where_it_left(self):
        ctx = offline()
        friend = first_session.NewFriend(ctx)
        spots = dict(host=[900, 0, 0], guest=[905, 0, 0])
        ctx.player_cell.return_value = 10
        ctx.my_position.side_effect = lambda who: spots[who]
        friend.expect_on_hosts_spot()
        spots["guest"] = [0, 0, 0]
        with self.assertRaisesRegex(TestFailure, "900.0 units"):
            friend.expect_on_hosts_spot()
        spots["guest"] = None
        with self.assertRaises(Inconclusive):
            friend.expect_on_hosts_spot()

    def test_host_must_first_stand_clear_of_the_departure_point(self):
        ctx = offline()
        friend = first_session.NewFriend(ctx)
        friend.left_at = [0, 0, 0]
        ctx.stage_spot.return_value = [50, 0, 0]
        ctx.load_home.return_value = dict(position=[400, 0, 0])
        ctx.my_position.return_value = [50, 0, 0]
        with self.assertRaisesRegex(Inconclusive, "50.00 units apart"):
            friend.host_moves_away()
        self.assertEqual(ctx.place_before.call_args.kwargs["position"], [400, 0, 0])
        ctx.my_position.return_value = [400, 0, 0]
        friend.host_moves_away()

    def test_clothes_must_show_on_both_games_and_a_missing_list_is_no_proof(self):
        worn = [dict(id=form) for form in first_session.PRISONER_CLOTHES]
        with patch.object(travel, "equipped", side_effect=lambda row, item, present:
                          [] if any(e["id"] == item for e in row) else [f"{item:X} not worn"]):
            self.assertFalse(travel.dressed(dict(guest=worn, host=worn), first_session.PRISONER_CLOTHES))
            self.assertEqual(travel.dressed(dict(guest=worn, host=worn[:1]), first_session.PRISONER_CLOTHES),
                             ["host 3CA00 not worn"])
        with self.assertRaises(Missing):
            travel.dressed(dict(guest=None, host=None), first_session.PRISONER_CLOTHES)

    def test_copy_body_is_what_the_host_reads_and_a_fresh_copys_skills_fail(self):
        # A Khajiit's own skills (racial bonuses) against a copy left at a fresh base's values.
        own = {6: 20.0, 8: 20.0, 13: 20.0, 14: 20.0, 15: 25.0, 16: 20.0}  # Sneak 15 +10, five more +5
        skills = {index: own.get(index, 15.0) for index in first_session.SKILLS}
        pools = dict(health=50.0, magicka=50.0, stamina=50.0, max_health=50.0, max_magicka=50.0, max_stamina=50.0)
        spells = dict.fromkeys(first_session.KHAJIIT_SPELLS, True)
        games = dict(guest=(0x14, skills, spells), host=(0xFF000ABC, dict.fromkeys(skills, 5.0), spells))
        ctx = offline()
        ctx.player_snapshot.return_value = dict(identity=dict(level=1), values=pools)
        ctx.form_save.return_value = dict(data="0138040a")
        ctx.actor_value.side_effect = lambda game, form, index: games[game][1][index]
        ctx.has_spell.side_effect = lambda game, form, spell: games[game][2][spell]
        friend = first_session.NewFriend(ctx)
        friend.copy = 0xFF000ABC
        world = dict(world={str(0xFF000ABC): dict(identity=dict(level=1), values=pools)})
        with patch.object(first_session, "status", return_value=world) as read:
            row = dict(guest=friend._body("guest", 0x14), copy=friend._body("host", friend.copy))
        read.assert_called_once_with(ctx, "host")
        self.assertEqual(ctx.form_save.call_args_list[1], call("host", 0xFF000ABC, base=True, flags=0x800))
        problems = join.copy_body_problems(row)
        self.assertEqual(len(problems), 18)
        self.assertIn("copy skill 15 was 5.0, expected 25.0", problems)
        games["host"] = games["guest"]
        with patch.object(first_session, "status", return_value=world):
            row["copy"] = friend._body("host", friend.copy)
        self.assertEqual(join.copy_body_problems(row), [])
        for change in (dict(level=2), dict(max_health=60.0), dict(face="0138040b"), {"spell 12FCD": False}):
            self.assertEqual(len(join.copy_body_problems(dict(row, copy=row["copy"] | change))), 1, change)
        with self.assertRaises(Missing):
            join.copy_body_problems(dict(row, copy=row["copy"] | {"skill 6": None}))

    def test_a_copys_face_written_into_the_shared_block_fails(self):
        # A copy's sliders written through the block every face-less base shares (24b2d5abc): the fox read them.
        clean = dict(shared=True, unset=True)
        self.assertEqual(join.shared_face_problems(dict(host=clean, guest=clean)), [])
        self.assertEqual(join.shared_face_problems(dict(host=clean, guest=dict(clean, unset=False))),
                         ["guest unset was False, expected True"])
        self.assertEqual(join.shared_face_problems(dict(host=dict(clean, shared=False), guest=clean)),
                         ["host shared was False, expected True"])
        with self.assertRaises(Missing):
            join.shared_face_problems(dict(host=clean, guest=None))

    def test_kept_record_reports_every_lost_fact_and_rejects_an_unreadable_bag(self):
        row = dict(key="abc", name="Ana", items={"0:64B3D": 1}, spells=["0:12FCD"])
        self.assertFalse(travel.kept(row, "abc", name="Ana", items={SWEETROLL: 1}, spells=[0x12FCD]))
        problems = travel.kept(row, "abc", name="Bo", items={SWEETROLL: 2}, spells=[0x12FCC])
        self.assertEqual(len(problems), 3)
        self.assertTrue(travel.kept(dict(row, items={}), "abc", items={SWEETROLL: 1}))
        self.assertEqual(travel.kept({}, "abc", items={SWEETROLL: 1}), ["host has no kept character abc"])
        with self.assertRaises(Missing):
            travel.kept(dict(row, items=None), "abc", items={SWEETROLL: 1})
        # The race's own spells come with the race: the record names the Khajiit, not its two abilities.
        row = dict(row, race="0:13745", spells=["0:12FCD", "0:12FCC"])
        self.assertFalse(travel.kept(row, "abc", spells=first_session.BASE_SPELLS, race=0x13745))
        self.assertEqual(travel.kept(dict(row, race="0:13740"), "abc", race=0x13745),
                         ["kept race 0:13740, expected 0:13745"])
        self.assertEqual(len(travel.kept(dict(row, spells=[]), "abc", spells=first_session.BASE_SPELLS)), 2)
        with self.assertRaises(Missing):
            travel.kept(dict(row, race=None), "abc", race=0x13745)


class Dungeon(unittest.TestCase):
    def test_plate_requires_down_then_up_and_guest_state_is_judged_once(self):
        ctx = offline()
        trip = dungeon.DungeonTrip(ctx)
        ctx.plate_state.side_effect = ["waiting", "intrigger", "waiting", "intrigger"]
        trip.guest_crosses_plate()
        self.assertEqual(ctx.plate_state.call_count, 3)
        ctx.press.assert_called_once_with("guest", "forward")
        ctx.release.assert_called_once_with("guest", "forward")
        with self.assertRaisesRegex(TestFailure, "intrigger"):
            trip.expect_guest_plate_quiet()
        self.assertEqual(ctx.plate_state.call_count, 4)

    def test_hit_observes_the_wolfs_flag_against_its_attacker_and_never_repeats_a_cast_to_get_health(self):
        ctx = offline()
        ctx.host_npc_health.return_value = 10
        ctx.host_world.return_value = dict(state=dict(dead=False), values=dict(health=10))
        rpc = ctx.game.return_value.rpc
        rpc.return_value = dict(ok=True, in_kill_move=True)
        dungeon.strike_until_down(ctx, "", "melee", 42, 42, 20)
        rpc.assert_called_once_with(dict(cmd="kill_move_check", attacker=42, victim=20))
        ctx.attack.assert_called_once_with("")
        with self.assertRaisesRegex(TestFailure, "health"):
            dungeon.strike_until_down(ctx, "client", "spell", 43, 42, 41)
        ctx.cast_spell.assert_called_once_with("client", 43, FIREBOLT)
        rpc.assert_called_with(dict(cmd="kill_move_check", attacker=42, victim=41))
        ctx.host_world.return_value = dict(state=dict(dead=True), values=dict(health=0))
        dungeon.strike_until_down(ctx, "client", "spell", 43, 42, 41)
        self.assertEqual(rpc.call_count, 4)
        with self.assertRaises(Missing):
            travel.action_finished(dict(missing=[], values=dict(IsCastingRight=False), casters=[]), RIGHT_HAND)

    def test_looted_gold_is_the_guests_alone_and_its_record_must_follow(self):
        ctx = offline()
        bags = dict(host=100, guest=20, record=20)
        ctx.item_count.side_effect = lambda who, holder, item: bags[who]
        ctx.player_command.side_effect = lambda who, command: dict(count=bags["record"])
        before = journeys.Bags(ctx, GOLD)
        bags.update(guest=70, record=70)
        before.expect_gained(GOLD, guest=50, host=0)
        bags["host"] = 150
        with self.assertRaisesRegex(TestFailure, "host"):
            before.expect_gained(GOLD, guest=50, host=0)
        bags.update(host=100, record=20)
        with self.assertRaisesRegex(TestFailure, "record"):
            before.expect_gained(GOLD, guest=50, host=0)
        bags["record"] = None
        with self.assertRaises(Inconclusive):
            before.expect_gained(GOLD, guest=50, host=0)


class TownVisit(unittest.TestCase):
    def test_town_cleanup_removes_only_its_own_save_files(self):
        ctx = offline()
        ctx.player_cell.return_value = 30
        ctx.container_items.return_value = {}
        ctx.menus.return_value = []
        ctx.dialogue.return_value = {}
        ctx.player_record.return_value = dict(name="Host")
        ctx.guest_receives_save.return_value = nullcontext()
        ctx.saves_written.side_effect = lambda path: path.exists

        def write(who, command):
            path = folder / (command.removeprefix("save ") + ".ess")
            path.write_bytes(b"TESV_SAVEGAME")
            path.with_suffix(".skse").write_bytes(b"SKSE")

        ctx.console_on.side_effect = write
        with TemporaryDirectory() as root, patch("coop_harness.actions.native_save.save_path",
                                                 side_effect=lambda ctx, who, name: folder / f"{name}.ess"):
            folder = Path(root)
            with town_visit.town_visit(ctx) as visit:
                visit.character = dict(name="Guest", key="abc", level=5)
                visit.sweet_rolls = 3
                first = visit.host_saves()
                replaced = folder / f"{first.name}.ess"
                replaced.write_bytes(b"another game saved here")
            self.assertEqual(ctx.cleanup_errors, [])
            self.assertEqual(list(folder.iterdir()), [replaced])
            self.assertEqual(replaced.read_bytes(), b"another game saved here")

    def test_the_guest_buys_once_and_its_own_speech_is_judged(self):
        ctx = offline()
        visit = town_visit.TownVisit(ctx, files=None)
        visit.speech = dict(trader=15.0, other=20.0)
        with patch.object(town_visit.shop, "buy_first", autospec=True) as buys, \
                patch.object(town_visit.shop, "expect_speech", autospec=True) as judged:
            visit.guest_buys_first_item()
        buys.assert_called_once_with(ctx, "client")
        judged.assert_called_once_with(ctx, "client", visit.speech)

    def test_purchase_needs_real_loot_on_the_guest_and_in_the_hosts_record(self):
        ctx = offline()
        ctx.carried_gold.return_value = dict(host=50, guest=40, record=40)
        ctx.container_items.return_value = {GOLD: 40, 12: 1, 18: 3}
        ctx.item_count.side_effect = lambda who, holder, item: {12: 0, 18: 1}[item]
        record = {12: 1, 18: 3}
        ctx.player_command.side_effect = lambda who, command: dict(count=record[command["item"]])
        gold, bags = {"": 50, "client": 55}, dict(host={18: 1}, guest={18: 2})
        self.assertEqual(town_visit.purchase(ctx, gold, bags), {"": 50, "client": 40})
        self.assertNotIn("client_on_host", [name for name, *_ in ctx.mock_calls])
        record[18] = 2
        with self.assertRaisesRegex(TestFailure, "12"):
            town_visit.purchase(ctx, gold, bags)
        ctx.container_items.return_value = {GOLD: 40}
        with self.assertRaisesRegex(TestFailure, "no item"):
            town_visit.purchase(ctx, gold, dict(host={}, guest={}))

    def test_spending_money_must_be_on_both_players(self):
        self.assertFalse(travel.funded(dict(host=10000, guest=10500, record=10500), 10000))
        self.assertEqual(travel.funded(dict(host=0, guest=10500, record=10500), 10000),
                         ["host carries 0 gold, expected at least 10000"])
        with self.assertRaises(Missing):
            travel.funded(dict(host=None, guest=10500, record=10500), 10000)

    def test_reload_rejects_same_world_and_checks_payload_on_the_exact_joined_reading(self):
        ctx = offline()
        visit = town_visit.TownVisit(ctx, ExitStack())
        saved = town_visit.Saved("Chosen", "abc", 5, {}, {}, 3)
        first = dict(world=3, outcome="joined", payload_bytes=2, from_store=True)
        joined = dict(first, world=4)
        ctx.join_status.side_effect = [dict(timings=t) for t in (first, joined, joined, dict(joined, payload_bytes=0))]
        visit.host_loads(saved)
        with self.assertRaisesRegex(TestFailure, "payload_bytes"):
            visit.expect_loaded_from_guests_store()
        self.assertEqual(ctx.join_status.call_count, 3)
        ctx.console_on.assert_called_once_with("host", "load Chosen")
        self.assertTrue(travel.reload_timing(dict(first, payload_bytes=0), first, joined=True))
        ctx.join_status.side_effect = [dict(timings=t) for t in (first, joined, dict(joined, payload_bytes=0))]
        visit.host_loads(saved)
        visit.expect_loaded_from_guests_store()
