"""Replay the solo seat, both directions of the ride, and the older recorded transitions offline."""
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.mounts import landing_pose
from .checks import Missing, mounted_join, rides
from .common import ACTIVATE_KEY, HOME_CELL, HORSE, RIVER_CELL
from .errors import GameCrash, Inconclusive, TestFailure
from .objects import AnimTrace
from .scenarios import mounts, native_mounts
from .session import Session

HOST_HORSE = 0xFF001011
GUEST_HORSE = 0xFF002022
SUBJECT = 0x200001011


def poll(label, read, seconds, *, explain=None):
    if result := read():
        return result
    raise TestFailure(f"{label} after {seconds}s: {explain() if explain else 'not ready'}")


def actor(subject, *, player=False, copy=False, riding=False, ridden=False, x=4000):
    return dict(role="copy" if copy else "own", player=player, mod=dict(session_id=subject, life=4, fade_state=0),
                state=dict(sit_sleep=3 if riding else 0), pose=dict(pelvis=71, floor_gap=3),
                placement=dict(position=[x, 200, 8], rotation=[0, 0, 0], riding=riding, ridden=ridden,
                               getting_on_off=False, cell=37))


def view(guest, *, x=4000):
    horse = GUEST_HORSE if guest else HOST_HORSE
    return {"20": actor(2 if guest else 1, player=True, riding=True, x=x),
            "31": actor(1 if guest else 2, player=True, copy=True, riding=True, x=x),
            str(horse): actor(SUBJECT, copy=guest, ridden=True, x=x)}


class SoloJoin(unittest.TestCase):
    def test_horse_must_be_local_rendered_and_faded_before_the_approach(self):
        horse = dict(form=HOST_HORSE, handle=3, mode="local", dead=False, model=True, yaw=0,
                     position=[3, 4, 5], root=[3, 4, 5])
        self.assertFalse(mounted_join.ready(dict(horse=horse, fade_state=0)))
        self.assertTrue(mounted_join.ready(dict(horse=horse, fade_state=1)))
        self.assertEqual(len(mounted_join.ready(dict(horse=dict(horse, mode="copy", root=None, dead=True)))), 3)
        with self.assertRaises(Missing):
            mounted_join.ready(dict(horse=horse))
        self.assertFalse(mounted_join.original(horse, horse))
        self.assertEqual(len(mounted_join.original(dict(form=10, handle=4), horse)), 2)

    def test_entry_requires_native_link_and_both_graphs(self):
        row = dict(sit=3, riding=True, changing=False, ridden=True, bIsRiding=True, bIsSynced=False, horse_synced=False)
        self.assertEqual(mounted_join.seated(row), [])
        self.assertEqual(len(mounted_join.seated(dict(row, sit=2, riding=False, changing=True, ridden=False))), 4)
        self.assertEqual(len(mounted_join.seated(dict(row, bIsRiding=False, bIsSynced=True, horse_synced=True))), 3)
        with self.assertRaises(Missing):
            mounted_join.seated(dict(row, horse_synced=0))

    def test_missing_installation_read_differs_from_refused_transfer(self):
        with patch.object(native_mounts.pickup, "connect"), patch.object(native_mounts.population, "census") as ready:
            ctx = Mock(failure=TestFailure)
            ctx.player_command.return_value = dict(session={})
            with self.assertRaises(Inconclusive):
                native_mounts.connect(ctx)
            ctx.player_command.return_value = dict(session=dict(transfer=False))
            with self.assertRaises(TestFailure) as error:
                native_mounts.connect(ctx)
            self.assertEqual(error.exception.verdict, "FAIL")
            ready.assert_not_called()
            ctx.player_command.return_value = dict(session=dict(transfer=True))
            native_mounts.connect(ctx)
            self.assertEqual(ready.call_args.kwargs["timeout"], 20)


class RideEvidence(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = Session()
        self.addCleanup(ctx.close)
        ctx.wait_for = Mock(side_effect=poll)
        ctx.observe = Mock()
        self.host, self.guest = view(False), view(True)
        for game, snapshot in zip(ctx.games, (self.host, self.guest)):
            game.read_status = Mock(return_value=dict(world=snapshot, session=dict(active=True)))
            game.rpc = Mock(side_effect=AssertionError("unexpected RPC"))
        ctx.graph_bools = Mock(return_value=dict(bIsSynced=False))
        ctx.name_handle("horse", {"host": HOST_HORSE, "guest": GUEST_HORSE})
        ctx.hold_key = Mock()
        ctx.tap_key = Mock()

    def test_seat_and_timeout_use_a_single_snapshot_and_every_horse_graph(self):
        self.host["62"] = actor(62, ridden=True)
        self.ctx.graph_bools.side_effect = [dict(bIsSynced=True), dict(bIsSynced=True)]
        self.host["20"]["state"]["sit_sleep"] = 2
        with self.assertRaisesRegex(TestFailure, "sit.*bIsSynced.*bIsSynced"):
            self.ctx.wait_seated("")
        self.ctx.host.read_status.assert_called_once_with(live=True)
        self.assertEqual(self.ctx.graph_bools.call_count, 2)
        evidence = self.ctx.observe.call_args.kwargs
        self.assertEqual(evidence["differences"], rides.seated(json.loads(json.dumps(evidence["row"]))))
        self.ctx.graph_bools.side_effect = None
        self.host["20"]["state"]["sit_sleep"] = 3
        self.ctx.wait_seated("")
        self.ctx.graph_bools.return_value = {}
        with self.assertRaises(Inconclusive):
            self.ctx.wait_seated("")

    def test_an_unreadable_player_cannot_be_off(self):
        ctx = self.ctx
        ctx.guest.read_status.return_value = None
        with self.assertRaises(Inconclusive):
            ctx.wait_off("client")
        ctx.guest.read_status.return_value = dict(world={"20": actor(2, player=True)})
        ctx.wait_off("client")
        self.assertEqual(len(rides.off(dict(riding=True, changing=True, sit=3))), 3)
        for bad in (dict(), dict(riding=0, changing=False, sit=0), dict(riding=False, changing=False, sit=False)):
            with self.assertRaises(Missing):
                rides.off(bad)

    def test_negative_prompt_requires_an_actual_string_and_positive_prompt_keeps_the_last_text(self):
        ctx = self.ctx
        ctx.player_command = Mock(side_effect=[dict(text=""), {}, dict(text="Talk"), dict(text="Ride Horse")])
        self.assertEqual(ctx.expect_prompt_lacks("", "horse"), {"prompt": ""})
        with self.assertRaises(Inconclusive):
            ctx.expect_prompt_lacks("", "horse")
        with self.assertRaisesRegex(TestFailure, "Talk") as error:
            ctx.prompt_offers("client", "horse")
        self.assertEqual(error.exception.verdict, "FAIL")
        self.assertEqual(ctx.observe.call_args.kwargs["row"], "Talk")
        ctx.prompt_offers("client", "horse")
        self.assertEqual(ctx.player_command.call_count, 4)

    def test_get_off_clears_a_foreign_target_and_waits_for_a_still_horse_before_one_press(self):
        ctx = self.ctx
        ctx.turn_to, ctx.wait_off = Mock(), Mock()
        ctx.guest.rpc.side_effect = [dict(ok=True, crosshair=44), dict(ok=True, crosshair=GUEST_HORSE)]
        with patch("coop_harness.actions.mounts.time.sleep") as sleep:
            ctx.get_off("client")
        self.assertEqual(ctx.turn_to.call_args.kwargs["pitch"], -20)
        sleep.assert_called_once_with(0.3)
        ctx.tap_key.assert_called_once_with("client", ACTIVATE_KEY)
        ctx.wait_off.assert_called_once_with("client")
        self.assertTrue(rides.still(dict(before=[0, 0, 0], after=[0, 0, 2])))
        ctx.guest.rpc.side_effect = [dict(ok=True)]
        with self.assertRaises(Inconclusive):
            ctx.get_off("client")
        self.assertEqual(ctx.tap_key.call_count, 1)

    def test_passenger_and_horse_roles_use_the_right_forms_in_one_poll(self):
        ctx = self.ctx
        ctx.passenger_seated("client", "horse")
        ctx.host.read_status.assert_called_once_with(live=True)
        ctx.guest.read_status.assert_called_once_with(live=True)
        ctx.horse_owned_by("horse", "host")
        with self.assertRaisesRegex(TestFailure, "host.*role.*guest.*role"):
            ctx.horse_owned_by("horse", "guest")
        self.host["31"]["state"]["sit_sleep"] = 2
        self.guest["20"]["placement"]["riding"] = False
        with self.assertRaisesRegex(TestFailure, "host.*sit.*guest.*riding"):
            ctx.passenger_seated("client", "horse")
        del self.host["31"]
        with self.assertRaisesRegex(TestFailure, "passenger absent") as bad:
            ctx.passenger_seated("client", "horse")
        self.assertEqual(bad.exception.verdict, "FAIL")

    def test_both_copy_distances_are_horizontal_and_missing_coordinates_never_pass(self):
        self.host["31"]["placement"]["position"] = [4080, 200, 500]
        self.ctx.riders_with_horse("horse")
        for snapshot in (self.host, self.guest):
            snapshot["31"]["placement"]["position"] = [4081, 200, 0]
        with self.assertRaisesRegex(TestFailure, "host.*81.*guest.*81"):
            self.ctx.riders_with_horse("horse")
        self.host["31"]["placement"]["position"] = None
        self.guest["31"]["placement"]["position"] = [4000, 200, 8]
        with self.assertRaises(Inconclusive):
            self.ctx.riders_with_horse("horse")

    def test_forward_compares_both_3d_distances_and_a_lost_rider_ends_the_drive(self):
        ctx = self.ctx
        ctx.worlds = Mock(side_effect=[(view(False), view(True)), (view(False, x=4300), view(True, x=4300))])
        ctx.drives("", "horse")
        ctx.hold_key.assert_called_once_with("", "w", 2.5)
        ctx.worlds.side_effect = [(view(False), view(True)), (view(False, x=4299), view(True, x=4270))]
        with self.assertRaisesRegex(TestFailure, "host.*299.*guest.*270"):
            ctx.drives("", "horse")
        self.host["31"]["placement"]["riding"] = False
        ctx.worlds.side_effect = [(view(False), view(True)), (self.host, self.guest)]
        with self.assertRaisesRegex(TestFailure, "riders stayed aboard"):
            ctx.drives("", "horse")
        self.assertEqual(ctx.hold_key.call_count, 3)
        self.assertEqual(ctx.worlds.call_count, 6)

    def test_missing_start_cannot_create_distance_and_the_key_is_never_sent(self):
        del self.host[str(HOST_HORSE)]["placement"]["position"]
        with self.assertRaises(Inconclusive):
            self.ctx.drives("", "horse")
        self.host[str(HOST_HORSE)] = actor(SUBJECT, ridden=True)
        del self.guest["31"]["mod"]["life"]
        with self.assertRaises(Inconclusive):
            self.ctx.drives("", "horse")
        self.ctx.hold_key.assert_not_called()

    def test_ride_out_uses_the_six_horse_rays_and_releases_forward_on_failure(self):
        ctx = self.ctx
        ctx.act, ctx.press, ctx.release = Mock(), Mock(), Mock(side_effect=TestFailure("release failed"))
        ctx.guest.rpc.side_effect = [dict(ok=True, ray=dict(hit=False)) for _ in range(6)]
        with self.assertRaisesRegex(TestFailure, "rode 0.0 units"):
            ctx.ride_out("client", "horse")
        self.assertEqual([request.args[0]["from"][2] for request in ctx.guest.rpc.call_args_list], [38, 108] * 3)
        ctx.press.assert_called_once_with("client", "forward")
        ctx.release.assert_called_once_with("client", "forward")
        self.assertEqual([str(error) for error in ctx.cleanup_errors], ["release failed"])

    def test_landing_pose_uses_measured_floor_gap_not_a_default_height(self):
        rider = actor(2, player=True)
        self.assertEqual(landing_pose(rider), dict(pelvis=68, sit=0, riding=False))
        del rider["pose"]["floor_gap"]
        with self.assertRaises(Missing):
            landing_pose(rider)

    def test_landing_needs_two_still_positions_at_horse_height_and_a_nearby_copy(self):
        self.assertFalse(rides.landed(dict(before=[3, 4, 18], after=[3, 4, 19]), 0))
        self.assertEqual(len(rides.landed(dict(before=[3, 4, 58], after=[3, 4, 60]), 0)), 2)
        self.assertFalse(rides.nearby(dict(host=[0, 0, 0], guest=[0, 0, 45]), 60))
        self.assertTrue(rides.nearby(dict(host=[0, 0, 0], guest=[0, 0, 60]), 60))


class RoundTrips(unittest.TestCase):
    def setUp(self):
        ctx = self.ctx = Session()
        self.addCleanup(ctx.close)
        ctx.wait_for = Mock(side_effect=poll)
        ctx.observe = Mock()
        self.views = {"": view(False), "client": view(True)}
        for game in ctx.games:
            game.read_status = Mock(return_value=dict(world=self.views[game.name]))
            game.rpc = Mock(side_effect=AssertionError("unexpected RPC"))
        self.writer = ""
        self.copy = GUEST_HORSE
        self.online = True
        ctx.graph_stream = Mock(side_effect=self.graphs)
        ctx.local_player = Mock(side_effect=[dict(local_actors={}), dict(local_actors={
            str(HOST_HORSE - 1): dict(identity=dict(base=7)), str(HOST_HORSE): dict(identity=dict(base=int(HORSE, 16)))})])
        ctx.host_npc_state = Mock(return_value=dict(session_id=SUBJECT))
        ctx.copy_of = Mock(return_value=self.copy)
        ctx.check_desync = Mock(return_value=["unrelated [host 00000123, sid 8]"])
        ctx.graph_bools = Mock(return_value=dict(bIsSynced=False))
        ctx.saves_written = Mock(return_value=lambda: True)
        ctx.game_state = Mock(side_effect=lambda _: dict(online=self.online))
        ctx.use = Mock(side_effect=self.board)
        ctx.tap_key = Mock(side_effect=lambda *_: self.off())
        ctx.disconnect_client = Mock(side_effect=self.disconnect)
        for name in ("act", "console_on", "both_go", "save_game", "rejoin_client", "press", "release"):
            setattr(ctx, name, Mock())

    def board(self, game, horse):
        self.writer = game
        for who, snapshot in self.views.items():
            snapshot["31" if who == game else "20"] = actor(9, player=True, copy=who == game)

    def graphs(self, game, request):
        self.assertEqual(request, {})
        return dict(actors=[dict(session_id=SUBJECT, form=self.copy if game.name else HOST_HORSE,
                                 role="owner" if game.name == self.writer else "copy")])

    def off(self):
        self.writer = ""
        for snapshot in self.views.values():
            for row in snapshot.values():
                row["placement"].update(ridden=False, riding=False)
                row["state"]["sit_sleep"] = 0

    def disconnect(self):
        self.online = False
        self.off()
        del self.views[""]["31"]

    def test_host_gets_on_the_host_reference_and_checks_the_host_rider_too(self):
        mounts.scenario_host_rides_horse(self.ctx)
        self.ctx.use.assert_called_once_with("", HOST_HORSE)
        self.ctx.tap_key.assert_called_once_with("", ACTIVATE_KEY)
        wrong = ["player [host 00000014, sid 4]", "player [client 00000014, sid 5]",
                 f"horse [host FF001011, sid {SUBJECT}]", "cow [host 00000042, sid 17]"]
        self.assertEqual(rides.while_riding(wrong, SUBJECT, "host"), wrong[:3])
        self.assertEqual(rides.while_riding(wrong, SUBJECT, "guest"), wrong[1:3])
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_guest_takes_only_the_horse_stream_and_returns_it_before_deletion(self):
        ctx = self.ctx
        mounts.scenario_guest_rides_host_horse(ctx)
        ctx.use.assert_called_once_with("client", GUEST_HORSE)
        ctx.tap_key.assert_called_once_with("client", ACTIVATE_KEY)
        self.assertEqual([c.args[0].name for c in ctx.graph_stream.call_args_list], ["client", "", "client", ""])
        self.assertEqual(ctx.console_on.call_args_list, [call("", f"player.placeatme {HORSE} 1"),
                                                       call("", "FF001011.disable"), call("", "FF001011.markfordelete")])
        self.assertEqual(ctx.both_go.call_args, call(HOME_CELL))
        ctx.save_game.assert_called_once_with("", "PartyMountCleanup")
        self.assertEqual(ctx.cleanup_errors, [])

    def test_an_unlinked_form_is_a_gap_but_a_different_subject_is_a_replacement(self):
        ride = mounts.RoundTrip(self.ctx, "client")
        ride.copy, ride.subject, ride.rider_copy = self.copy, SUBJECT, 31
        link = self.views["client"][str(self.copy)]["mod"]
        link["session_id"] = -1
        with self.assertRaises(Inconclusive):
            ride.mount("guest")
        link["session_id"] = SUBJECT + 1
        with self.assertRaisesRegex(TestFailure, "replaced") as error:
            ride.mount("guest")
        self.assertEqual(error.exception.verdict, "FAIL")
        self.ctx.graph_stream.assert_not_called()

    def test_wrong_writer_and_wrong_npc_role_are_separate_findings(self):
        row = dict(horse=dict(role="copy", ridden=True), rider=dict(riding=True), writer="owner")
        self.assertFalse(rides.mounted(row, "guest", "guest"))
        row["horse"].update(role="own", ridden=False)
        row.update(writer="copy", rider=None)
        self.assertEqual(len(rides.mounted(row, "guest", "guest")), 4)
        self.assertEqual(len(rides.dismounted(row, "guest")), 2)

    def test_guest_departure_keeps_host_check_and_rejoin_without_a_dismount_press(self):
        ctx = self.ctx
        mounts.scenario_mounted_guest_leaves(ctx)
        ctx.tap_key.assert_not_called()
        ctx.disconnect_client.assert_called_once_with()
        ctx.rejoin_client.assert_called_once_with()
        self.assertEqual(ctx.graph_stream.call_args, call(ctx.host, {}))
        self.assertEqual(ctx.cleanup_errors, [])

    def test_travel_follows_the_same_horse_subject_to_a_new_guest_form(self):
        def travel(where, command=None):
            if command == RIVER_CELL:
                guest = self.views["client"]
                self.copy += 1
                guest[str(self.copy)] = guest.pop(str(GUEST_HORSE))
                guest[str(GUEST_HORSE)] = actor(7)
                guest["20"]["placement"]["cell"] = guest[str(self.copy)]["placement"]["cell"] = 91

        self.ctx.both_go.side_effect = travel
        mounts.scenario_party_travel_mounted_guest(self.ctx)
        self.assertEqual(self.ctx.both_go.call_args_list[1], call("river", RIVER_CELL))
        self.assertEqual(self.ctx.cleanup_errors, [])
        row = dict(horse=dict(cell=12), rider=dict(cell=13))
        self.assertTrue(rides.arrived(row))
        with self.assertRaises(Missing):
            rides.arrived(dict(horse={}, rider={}))

    def test_border_crossing_holds_forward_until_the_grid_changes_then_releases(self):
        ctx = self.ctx
        ctx.clear_way = Mock(return_value=90)
        def move(*args):
            self.views["client"]["20"]["placement"]["position"][0] += 100

        ctx.press.side_effect = move
        mounts.scenario_guest_rides_across_border(ctx)
        ctx.clear_way.assert_called_once_with("client", [90], 296)
        ctx.press.assert_called_once_with("client", "forward")
        ctx.release.assert_called_once_with("client", "forward")
        self.assertEqual(ctx.act.call_args.args[1]["turn"], {"yaw": 90, "rate": 180})
        self.assertEqual(ctx.cleanup_errors, [])
        self.assertTrue(rides.followed(dict(horse=dict(position=[200, 0, 0]), rider=[0, 0, 0])))
        self.assertTrue(rides.distance_ridden([4096, 0, 0], [4000, 0, 0], 100))
        self.assertFalse(rides.crossed([-1, 0, 0], [0, 0, 0]))

    def test_blocked_route_is_setup_and_a_crash_is_never_another_candidate(self):
        ctx = self.ctx
        ctx.clear_way = Mock(side_effect=TestFailure("tree"))
        with self.assertRaises(Inconclusive):
            mounts.scenario_guest_rides_across_border(ctx)
        ctx.press.assert_not_called()
        ctx.clear_way = Mock(side_effect=GameCrash("crash"))
        with self.assertRaises(GameCrash):
            mounts.RoundTrip(ctx, "client").cross_border()
        self.assertEqual(ctx.clear_way.call_count, 1)

    def test_timeout_does_not_repeat_activate_or_let_cleanup_replace_the_failure(self):
        ctx = self.ctx
        ctx.tap_key.side_effect = None
        ctx.save_game.side_effect = TestFailure("save error")
        with self.assertRaisesRegex(TestFailure, "writer.*riding") as failed:
            mounts.scenario_guest_rides_host_horse(ctx)
        self.assertEqual(failed.exception.verdict, "FAIL")
        ctx.tap_key.assert_called_once_with("client", ACTIVATE_KEY)
        self.assertEqual(ctx.console_on.call_count, 1)
        self.assertIn("save error", str(ctx.cleanup_errors[-1]))


class RiderTraces(unittest.TestCase):
    def setUp(self):
        self.forms = dict(host=[20, 31], guest=[20, 31])
        self.bodies = {who: [dict(id=form, t=i*16000, pelvis=[0, 0, z], world=9, actor_life=4,
                                  subject=form, position_3d=[0, 0, 0])
                             for i, z in enumerate([10, 20, 30, 40]) for form in forms]
                       for who, forms in self.forms.items()}
        self.events = {who: [dict(kind="clips", actor=form, t=0, clips=["Idle"], detail={"Idle": dict(loaded=True)})
                             for form in forms] for who, forms in self.forms.items()}

    def review(self, **options):
        return rides.smooth_riders(self.forms, self.bodies, self.events, **options)

    def test_only_boarding_allows_the_two_close_snaps_per_body(self):
        # party-shares-a-horse measured 169 to the seat and another 73 to the pose.
        track = self.bodies["guest"][1::2]
        for row, z in zip(track, (0, 169, 242, 242)):
            row["pelvis"][2] = z
        self.assertEqual(len(self.review().failures), 2)
        report = self.review(snap=220, pop=0.05)
        self.assertFalse(report.failures or report.missing)
        self.assertEqual(len(report.notes), 2)
        self.assertEqual(len(self.review(snap=220, pop=0.015).failures), 1)
        track[-1]["pelvis"][2] += 70
        self.assertIn("guest 1F", self.review(snap=220, pop=0.05).failures[0])

    def test_clip_gap_and_taken_entry_event_survive_missing_samples_on_the_other_game(self):
        self.events["host"] += [dict(kind="input", actor=20, t=11, event="HorseEnter", taken=False),
                                dict(kind="clips", actor=20, t=10, clips=[], detail={}),
                                dict(self.events["host"][0], t=100010),
                                dict(kind="graph", actor=31, t=101000, event="pa_HorseEnter")]
        self.bodies["guest"].clear()
        self.events["guest"].clear()
        report = self.review(forbid=("HorseEnter", "pa_HorseEnter"))
        self.assertEqual(len(report.failures), 2)
        self.assertIn("no clip playing", " ".join(report.failures))
        self.assertIn("played pa_HorseEnter", " ".join(report.failures))
        self.assertIn("no clip observations", " ".join(report.missing))
        self.assertIn("body samples", " ".join(report.missing))

    def test_a_replaced_rider_is_fatal_and_an_incomplete_frame_is_a_gap(self):
        self.bodies["guest"].pop(2)
        report = self.review()
        self.assertFalse(report.failures)
        self.assertIn("missing from a frame", " ".join(report.missing))
        self.bodies["host"][-1]["actor_life"] += 1
        self.assertIn("rider replaced", " ".join(self.review().failures))

    def test_each_recording_drains_both_games_and_keeps_motion_failure_despite_a_dropped_trace(self):
        ctx = Session()
        self.addCleanup(ctx.close)
        ctx.wait_for = Mock(side_effect=poll)
        ctx.observe = Mock()
        ctx.worlds = Mock(return_value=(view(False), view(True)))
        stops = []

        def reply(who, request):
            cmd = request["cmd"]
            if not request.get("stop"):
                return dict(ok=True, dropped=0, entries=[])
            stops.append((who, cmd))
            if cmd == "body_trace":
                return dict(ok=True, entries=self.bodies[who], dropped=int(who == "guest"))
            return dict(ok=True, entries=self.events[who])

        for game, who in zip(ctx.games, self.forms):
            game.rpc = Mock(side_effect=lambda request, timeout=3, who=who: reply(who, request))
        with tempfile.TemporaryDirectory() as folder, patch.dict("os.environ", COOP_TRACE_VIDEO="0"), \
                patch.object(AnimTrace, "_logs"), patch("coop_harness.objects.log"):
            ctx.run_dir = Path(folder)
            ctx.watch_riders()
            self.bodies["host"][-1]["pelvis"][2] = 140
            with self.assertRaisesRegex(TestFailure, "jumped.*dropped") as error:
                ctx.riders_smooth("get off")
            self.assertEqual(error.exception.verdict, "FAIL")
            self.assertCountEqual(stops, [(who, cmd) for who in self.forms for cmd in ("anim_trace", "body_trace")])
            self.assertFalse(ctx.OPEN_TRACES)
            step = ctx.observe.call_args.kwargs
            self.assertEqual(step["differences"], self.review().failures)
            path = Path(step["row"]["trace"])
            self.assertEqual(json.loads(path.read_text())["bodies"], self.bodies)
            self.assertTrue(path.with_name("trace.json").is_file())
            with self.assertRaises(Inconclusive):
                ctx.riders_smooth("get off")
            self.assertEqual(len(stops), 4)
