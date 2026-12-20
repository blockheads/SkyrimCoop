"""Replay the solo seat, both directions of the ride, and the older recorded transitions offline."""
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions.mounts import landing_pose
from .checks import Missing, mounted_join, rides
from .common import ACTIVATE_KEY, HOME_CELL, HORSE, INN_DOOR_OUTSIDE
from .errors import GameCrash, Inconclusive, TestFailure
from .objects import AnimTrace
from .actions import horse_race, horse_trap, horseback as mounts, native_mounts, saddle_fight
from .scenarios.movement import party_travel_mounted_guest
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
        ctx.floor_under = Mock(side_effect=lambda game, at: [at[0], at[1], 58])  # 50 units up the slope
        with self.assertRaisesRegex(TestFailure, "rode 0.0 units"):
            ctx.ride_out("client", "horse")
        rays = [request.args[0] for request in ctx.guest.rpc.call_args_list]
        self.assertEqual([round(ray["to"][2], 3) for ray in rays], [88, 158] * 3)
        for ray, height in zip(rays, [38, 108] * 3, strict=True):
            self.assertTrue(height < ray["from"][2] < height + 25)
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
        mounts.roundtrip(self.ctx, "")
        self.ctx.use.assert_called_once_with("", HOST_HORSE)
        self.ctx.tap_key.assert_called_once_with("", ACTIVATE_KEY)
        wrong = ["player [host 00000014, sid 4]", "player [client 00000014, sid 5]",
                 f"horse [host FF001011, sid {SUBJECT}]", "cow [host 00000042, sid 17]"]
        self.assertEqual(rides.while_riding(wrong, SUBJECT, "host"), wrong[:3])
        self.assertEqual(rides.while_riding(wrong, SUBJECT, "guest"), wrong[1:3])
        self.assertEqual(self.ctx.cleanup_errors, [])

    def test_guest_takes_only_the_horse_stream_and_returns_it_before_deletion(self):
        ctx = self.ctx
        mounts.roundtrip(ctx)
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
        mounts.roundtrip(ctx, leave=True)
        ctx.tap_key.assert_not_called()
        ctx.disconnect_client.assert_called_once_with()
        ctx.rejoin_client.assert_called_once_with()
        self.assertEqual(ctx.graph_stream.call_args, call(ctx.host, {}))
        self.assertEqual(ctx.cleanup_errors, [])

    def travels(self, *, rider_stays=True, horse_x=4000):
        """The trip gives the guest a new horse form, and the old number to another horse."""
        ctx = self.ctx

        def fast_travel(instance, how, cell_before):
            how()
            guest = self.views["client"]
            self.copy += 1
            guest[str(self.copy)] = guest.pop(str(GUEST_HORSE))
            guest[str(GUEST_HORSE)] = actor(7)
            for game, horse in (("", HOST_HORSE), ("client", self.copy)):
                self.views[game][str(horse)]["placement"]["position"][0] = horse_x
            if not rider_stays:
                self.off()

        ctx.player_cell = Mock(return_value=37)
        ctx.travel = Mock(side_effect=fast_travel)
        ctx.follows, ctx.players_together = Mock(), Mock()

    def test_travel_follows_the_same_horse_subject_to_a_new_guest_form(self):
        ctx = self.ctx
        for rider_stays in (True, False):
            with self.subTest(rider_stays=rider_stays):
                self.setUp()
                ctx = self.ctx
                self.travels(rider_stays=rider_stays)
                party_travel_mounted_guest.run(ctx)
                ctx.console_on.assert_any_call("", f"fasttravel {INN_DOOR_OUTSIDE:X}")
                ctx.follows.assert_called_once_with("client", 37)
                self.assertEqual(ctx.tap_key.call_count, int(rider_stays))
                self.assertEqual(ctx.cleanup_errors, [])

    def test_a_horse_left_behind_fails_the_trip(self):
        self.travels(horse_x=9000)
        with self.assertRaisesRegex(TestFailure, "5000 units from its rider"):
            party_travel_mounted_guest.run(self.ctx)

    def test_arrival_needs_one_horse_and_both_games_to_agree_on_the_saddle(self):
        def rows(**guest):
            row = dict(shown=1, horse=dict(position=[0, 0, 0], ridden=True),
                       rider=dict(position=[9, 0, 0], riding=True))
            return dict(host=row, guest={**row, **guest})

        on_foot = dict(horse=dict(position=[0, 0, 0], ridden=False), rider=dict(position=[9, 0, 0], riding=False))
        self.assertFalse(rides.arrived(rows(), 500))
        self.assertRegex(str(rides.arrived(rows(**on_foot), 500)), "disagree")
        self.assertRegex(str(rides.arrived(rows(shown=2), 500)), "horses shown")
        self.assertEqual(rides.arrived(rows(horse=None), 500), ["[guest] horse absent after travel"])
        with self.assertRaises(Missing):
            rides.arrived(rows(horse=dict(ridden=True)), 500)

    def test_border_crossing_holds_forward_until_the_grid_changes_then_releases(self):
        ctx = self.ctx
        ctx.clear_way = Mock(return_value=90)
        def move(*args):
            self.views["client"]["20"]["placement"]["position"][0] += 100

        ctx.press.side_effect = move
        mounts.roundtrip(ctx, cross_border=True)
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
            mounts.roundtrip(ctx, cross_border=True)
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
            mounts.roundtrip(ctx)
        self.assertEqual(failed.exception.verdict, "FAIL")
        ctx.tap_key.assert_called_once_with("client", ACTIVATE_KEY)
        self.assertEqual(ctx.console_on.call_count, 1)
        self.assertIn("save error", str(ctx.cleanup_errors[-1]))


class SharedHorse(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=TestFailure, cleanup_errors=[], wait_for=poll)
        self.ctx.resolve.side_effect = lambda name, game: GUEST_HORSE if game else HOST_HORSE

    def test_both_riders_are_off_before_the_horse_is_removed(self):
        order = []
        self.ctx.get_off.side_effect = order.append
        self.ctx.unstage.side_effect = lambda: order.append("removed")
        with patch.object(mounts, "world"), patch.object(mounts, "body", return_value=dict(riding=True)):
            with self.assertRaisesRegex(TestFailure, "mid ride"), mounts.party_horse(self.ctx):
                raise TestFailure("mid ride")
        self.assertEqual(order, ["client", "", "removed"])

    def test_trap_must_lie_on_the_path_unsprung(self):
        row = dict(spot=[0, 400, 0], trap=dict(host=[0, 410, 5], guest=[0, 410, 5]), host_hits=[])
        self.assertFalse(rides.trap_laid(row, 60))
        self.assertEqual(len(rides.trap_laid(dict(row, trap=dict(host=[0, 500, 0], guest=[0, 0, 0])), 60)), 2)
        self.assertTrue(rides.trap_laid(dict(row, host_hits=[(0x14, 0)]), 60))
        with self.assertRaises(Missing):
            rides.trap_laid(dict(row, trap=dict(host=[0, 410, 5], guest=None)), 60)

    def test_a_second_trap_hit_during_the_copy_wait_fails(self):
        hit = dict(kind="hit", target=HOST_HORSE, cause=0)
        again = dict(hit, target=GUEST_HORSE)
        for late, passes in (({"": [hit]}, True), ({"": [hit, hit]}, False), ({"": [hit], "client": [again]}, False)):
            events = {"": [], "client": []}
            health = {"client": 100.0, "": 100.0}

            def copy_reads(ctx, game, actor):
                if game:
                    events.update(late)
                return health[game]

            with (patch.object(horse_trap, "event_cursors", return_value={"": 0, "client": 0}),
                  patch.object(horse_trap, "events_since", side_effect=lambda ctx, game, since: events[game]),
                  patch.object(horse_trap, "horse_health", side_effect=copy_reads)):
                trap = horse_trap.BearTrap(self.ctx, dict(host=1, guest=2), 210)
                health.update({"client": 95.4, "": 95.0})
                events[""] = [hit]
                trap.expect_horse_hit_once()
                if passes:
                    trap.expect_guest_shows_hit()
                else:
                    with self.assertRaisesRegex(TestFailure, "exactly one hit"):
                        trap.expect_guest_shows_hit()

    def test_a_swing_may_not_hurt_pair_or_stagger_the_passenger(self):
        row = dict(before=100.0, health=101.0, synced=False)
        self.assertFalse(rides.blow_passed(row))
        self.assertEqual(len(rides.blow_passed(dict(row, health=93.0, synced=True))), 2)
        for gap in (dict(health=None), dict(synced=None)):
            with self.assertRaises(Missing):
                rides.blow_passed({**row, **gap})
        quiet = dict(entries=3, events=["FootLeft"])
        self.assertFalse(rides.no_reaction({"guest": quiet, "guest copy": quiet}))
        self.assertEqual(rides.no_reaction({"guest": quiet, "guest copy": dict(entries=1, events=["recoilStart"])}),
                         ["guest copy played recoilStart"])
        with self.assertRaisesRegex(Missing, "guest copy"):
            rides.no_reaction({"guest": quiet, "guest copy": dict(entries=0, events=[])})

    def test_a_late_blow_fails_at_once_after_the_last_swing(self):
        self.ctx.host_npc_health.return_value = 2000.0
        fight = saddle_fight.SaddleFight(self.ctx, 40)
        fight.guest_before = 100.0
        self.ctx.graph_bools.return_value = dict(bIsSynced=False)
        self.ctx.player_health.return_value = 93.0
        with self.assertRaisesRegex(TestFailure, "reached its passenger") as failed:
            fight.watch_last_blow()
        self.assertEqual(failed.exception.verdict, "FAIL")

    def test_the_survivor_is_still_in_the_saddle(self):
        alive = dict(state=dict(dead=False), placement=dict(riding=True))
        self.assertFalse(rides.alive_aboard(alive))
        self.assertTrue(rides.alive_aboard(dict(alive, state=dict(dead=True))))
        with self.assertRaises(Missing):
            rides.alive_aboard({})

    def test_the_race_releases_activate_and_restores_the_line(self):
        race = object.__new__(horse_race.HorseRace)
        race.ctx = self.ctx
        self.ctx.together.side_effect = [TestFailure("lane"), []]
        self.ctx.landed_apart.return_value = 0
        with patch.object(horse_race, "exchanges"), self.assertRaisesRegex(TestFailure, "lane"):
            with race.over_the_internet():
                race.both_press_activate()
        self.assertEqual(self.ctx.together.call_count, 2)
        self.assertEqual(self.ctx.line_delay.call_args_list, [call(horse_race.LINE_DELAY_MS), call(0)])
        self.ctx.together.side_effect = None
        self.ctx.landed_apart.return_value = None
        with self.assertRaisesRegex(Inconclusive, "missing Activate timing"):
            race.both_press_activate()


class StagedRide(unittest.TestCase):
    """The pure readings around one press. A reading without the fact is never a clean answer."""

    def setUp(self):
        horse = dict(form=200, position=[0, 0, 0])
        self.row = dict(horse=horse, riders={"1": dict(position=[130, 0, 0], serial=9)}, first_person=True, target=200,
                        ride_prompt=True, mount_camera=True, eye=[0, 0, 70])

    def test_the_player_stands_at_the_flank_with_ride_on_this_horse(self):
        self.assertFalse(rides.beside(self.row, "1", 130) + rides.offers_ride(self.row))
        self.row.update(first_person=False, target=201, ride_prompt=False)
        self.row["riders"]["1"]["position"] = [160, 0, 0]
        self.assertEqual(len(rides.beside(self.row, "1", 130)), 2)
        self.assertEqual(len(rides.offers_ride(self.row)), 2)
        with self.assertRaises(Missing):
            rides.beside(self.row, "2", 130)

    def test_a_horse_that_slid_as_the_guest_stepped_out_of_it_is_still_beside(self):
        # native-mounted-join 20261220-125814 and 20261217-0144.
        for off, near in ((119.5, True), (146.1, True), (109, False), (151, False)):
            self.row["riders"]["1"]["position"] = [off, 0, 0]
            self.assertEqual(not rides.beside(self.row, "1", 130), near)

    def test_a_rider_presses_with_a_clear_crosshair_from_the_saddle_camera(self):
        self.assertFalse(rides.ready_to_exit(self.row))
        self.assertFalse(rides.ready_to_exit(dict(self.row, target=0)))
        self.assertIn("crosshair on 12C", " ".join(rides.ready_to_exit(dict(self.row, target=300))))
        self.assertTrue(rides.ready_to_exit(dict(self.row, mount_camera=False)))
        with self.assertRaises(Missing):
            rides.ready_to_exit(dict(self.row, target=None))

    def test_the_camera_rests_before_aiming(self):
        self.assertFalse(rides.camera_still(dict(before=self.row, now=self.row)))
        self.assertTrue(rides.camera_still(dict(before=self.row, now=dict(self.row, eye=[0, 0, 60]))))
        with self.assertRaises(Missing):
            rides.camera_still(dict(before=self.row, now=dict(self.row, eye=None)))

    def test_a_seat_is_replaced_only_by_another_seat(self):
        before = dict(host=self.row)
        for serial, replaced in ((9, False), (0, False), (10, True)):
            rows = dict(host=dict(riders={"1": dict(serial=serial)}))
            self.assertEqual(bool(rides.seats_replaced(before, rows)), replaced)

    def test_both_games_measure_the_ride(self):
        def rows(x):
            return {who: dict(horse=dict(position=[x, 0, 0])) for who in ("host", "guest")}

        self.assertFalse(rides.horses_ridden(rows(4000), rows(4400), 300) + rides.horses_crossed(rows(4000), rows(4400)))
        self.assertEqual(len(rides.horses_ridden(rows(0), rows(200), 300)), 2)
        self.assertEqual(len(rides.horses_crossed(rows(0), rows(400))), 2)
        one = dict(rows(4400), guest=rows(4000)["guest"])
        self.assertEqual(len(rides.horses_crossed(rows(4000), one)), 1)
        with self.assertRaises(Missing):
            rides.horses_ridden(rows(0), dict(rows(400), guest=dict(horse=dict(position=None))), 300)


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

    def test_the_step_after_a_stalled_frame_counts_with_it_but_a_jump_there_still_fails(self):
        # native-mounts, 2026-12-18: 93 ms showed 10 units, the next 29 ms the other 49. At a border, 46 ms then 71 units.
        def ridden(stall, gap, step):
            for row, t, z in zip(self.bodies["guest"][1::2], (0, stall, stall + gap, stall + gap + 16), (0, 10, 10 + step, 20 + step)):
                row.update(t=t * 1000, pelvis=[0, 0, z])
            for row, other in zip(self.bodies["guest"][::2], self.bodies["guest"][1::2]):
                row["t"] = other["t"]
            return self.review()

        report = ridden(93, 29, 49)
        self.assertFalse(report.failures or report.missing)
        self.assertIn("after a stalled frame", report.notes[0])
        self.assertIn("jumped 120.0", ridden(93, 29, 120).failures[0])
        self.assertIn("jumped 71.0", ridden(46, 5, 71).failures[0])
        self.assertIn("jumped 49.0", ridden(17, 29, 49).failures[0])

    def test_slow_frames_in_a_row_count_together_until_the_game_recovers(self):
        def steps(*frames):
            """(ms, units along z) a frame, after one even frame."""
            t, z, track = 0, 0.0, [(0, [0, 0, 0.0])]
            for ms, units in ((16, 8), *frames):
                t, z = t + ms * 1000, z + units
                track.append((t, [0, 0, z]))
            report = rides.RideReport()
            rides.check_steps(report, "horse", track, 0, 40.0, 0.0, 0.0)
            return report

        # native-mounts W2, 20261218-115621: four frames fall behind, the fifth shows the rest, 507 units/s in all.
        hitch = ((60, 12.9), (54, 16.4), (18, 17), (49, 14))
        report = steps(*hitch, (28, 45.7))
        self.assertFalse(report.failures)
        self.assertIn("after a stalled frame", report.notes[0])
        for label, frames in dict(
                border=((24, 11), (18, 10), (19, 11), (17, 9), (31, 70)),
                one_slow_frame=((16, 8), (49, 14), (28, 45.7)),
                too_far=(*hitch, (28, 95)),
                recovered=(*hitch, (28, 30), (16, 45.7)),
                there_and_back=((60, 60), (54, -60), (18, 17), (49, 14), (28, 45.7))).items():
            with self.subTest(label):
                self.assertTrue(steps(*frames).failures)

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
