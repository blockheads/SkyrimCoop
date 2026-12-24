"""The two native views can disagree even with the same apparent pose."""
import json
import tempfile
from contextlib import contextmanager
from itertools import count
import math
import unittest
from pathlib import Path
from unittest.mock import DEFAULT, Mock, call, patch

from .actions import native_mounts as mounts
from .checks import mounts as checks, rides
from .checks.riders import above_saddle, rider_motion, range_excess
from .objects import AnimTrace
from .session import Session
from .errors import TestFailure, GameCrash, Inconclusive
from .offline import Failed as Failure, polls
from .registrations import register_flows
from .registry import Registry
from .runner import Runner
from .scenarios.mounts import native_mounted_join, native_mounts


SADDLE = 130  # how high over its horse's feet a rider sits


def views(driver=None, passenger=False):
    result = {}
    for who, number in checks.PLAYERS.items():
        base = int(number) * 100
        body = dict(life=5, root=[10, 20, 0], position=[10, 20, 0], changing=False, paired=False, dead=False)
        horse = dict(body, form=base, handle=base, yaw=0, interaction=bool(driver), driver=base + int(driver) if driver else 0,
                     target=base if driver else 0, steering=number == driver)
        riders = {}
        for player in checks.PLAYERS.values():
            handle = base + int(player)
            seated = passenger or player == driver
            at = [10, 20, SADDLE if seated else 0]
            riders[player] = dict(body, root=at, position=[*at], form=handle, handle=handle, nodes=True, interaction=seated, rider=handle if seated else 0,
                                   target=base if seated else 0, pending=False, sit=3 if seated else 0, pose=seated,
                                   serial=handle + 10 if seated else 0, slot=horse["driver"] + 10 if driver else 0,
                                   adopted=False, graph=seated, controller=seated, installed=seated, readers=0,
                                   third_controllers=int(seated), first_controllers=0, collides=not seated,
                                   grounded=not seated)
        result[who] = dict(world=11, player=int(number), horse=horse, riders=riders,
                           mount_camera=passenger or number == driver)
    return result


POLLS = 12


def solo_start(ctx, sit=3, rider=False, mount=False):
    horse = dict(form=0xff001122, base=mounts.HORSE, handle=100, yaw=0, position=[100, 100, 0],
                 mode="local", model=True, root=[100, 100, 0], dead=False)
    placement = dict(riding=True, ridden=True, getting_on_off=False)
    player = dict(state={"sit_sleep": sit}, placement=placement)
    body = dict(mod={"fade_state": 0}, placement=placement)
    ctx.wait_for.side_effect = polls(1)
    ctx.player_command.side_effect = [dict(actors=[]), dict(actors=[horse]), dict(actor=body),
                                      dict(actor=player), dict(actor=body)]
    ctx.graph_bools.side_effect = [dict(bIsRiding=True, bIsSynced=rider), dict(bIsSynced=mount)]
    return horse


class NativeSeats(unittest.TestCase):
    def test_mounted_join_requires_explicit_selection(self):
        runner = Runner()
        runner.registry = Registry()
        register_flows(runner.registry)
        name = "native-mounted-join"
        self.assertEqual(runner.registry[name].fixture, "loaded")
        self.assertNotIn(name, runner.scenario_names([], None))
        self.assertNotIn(name, runner.scenario_names([], "mounts,join"))
        self.assertEqual(runner.scenario_names([name], None), [name])

    def test_only_the_hosts_original_seat_predates_the_binding_callbacks(self):
        rows = views("1", True)
        original = rows["host"]["riders"]["1"]
        self.assertTrue(checks.seat_problems(rows, "1", True, adopted=True))
        original.update(adopted=True, graph=False, controller=False, installed=False)
        self.assertFalse(checks.seat_problems(rows, "1", True, adopted=True))
        self.assertTrue(checks.seat_problems(rows, "1", True))
        original["third_controllers"] = 0
        self.assertTrue(checks.seat_problems(rows, "1", True, adopted=True))
        original["third_controllers"] = 1
        for who, player in (("host", "2"), ("guest", "1"), ("guest", "2")):
            with self.subTest(who=who, player=player):
                with patch.dict(rows[who]["riders"][player], adopted=True):
                    self.assertTrue(checks.seat_problems(rows, "1", True, adopted=True))
                with patch.dict(rows[who]["riders"][player], graph=False, installed=False):
                    self.assertTrue(checks.seat_problems(rows, "1", True, adopted=True))
        rows = views()
        rows["host"]["riders"]["1"]["adopted"] = True
        self.assertTrue(checks.seat_problems(rows))

    def test_no_session_starts_before_the_native_seat_is_ready(self):
        with patch.object(mounts.population, "fresh"), patch.object(mounts, "connect") as connect:
            for sit, rider, mount in ((2, False, False), (3, True, False), (3, False, True)):
                with self.subTest(sit=sit, rider=rider, mount=mount):
                    ctx = Mock(failure=Failure)
                    horse = solo_start(ctx, sit, rider, mount)
                    with self.assertRaisesRegex(Inconclusive, "seated"):
                        native_mounted_join.run(ctx)
                    ctx.activate_ref.assert_called_once_with("host", horse["form"], "horse")
                    ctx.place_before.assert_called_once_with("host", horse["form"], 130, bearing=90, rise=100)
            connect.assert_not_called()

    def test_an_exit_waits_for_ground_and_stable_capsules(self):
        ctx = Mock(failure=Failure)
        ride = mounts.Ride(ctx, 42)
        standing = views("1")
        guest = standing["guest"]["riders"]["2"]
        copy = standing["host"]["riders"]["2"]

        def check(label, observe, timeout, **kwargs):
            guest["grounded"] = False
            self.assertFalse(observe())
            guest["grounded"] = True
            self.assertFalse(observe())
            copy["collides"] = False
            self.assertFalse(observe())
            copy["collides"] = True
            self.assertFalse(observe())
            self.assertFalse(observe())
            return observe()

        ctx.wait_for.side_effect = check
        with (patch.object(mounts, "read", side_effect=lambda _ctx, who, _: standing[who]),
              patch.object(mounts, "monotonic", side_effect=[0, 0, 0.5, 0.5, 0.7, 0.9])):
            self.assertEqual(ride.expect_landed("guest gets off", ("guest",), lambda r: checks.seat_problems(r, "1")),
                             standing)

    def test_watcher_looks_at_saddle_height_from_the_climbing_side(self):
        ctx = Mock(failure=Failure)
        ctx.wait_for.side_effect = polls(1)
        ride = mounts.Ride(ctx, 7)
        ride.agreed = views()
        guest = ride.agreed["guest"]
        guest["eye"] = [-340, 20, 115]
        with patch.object(mounts, "read", return_value=guest):
            ride.watch_from_flank("guest", swap=False)
        ctx.place_before.assert_called_once_with("guest", guest["horse"]["form"], 350, bearing=270)
        ctx.held_a_frame.assert_called_once_with("guest")
        self.assertEqual(ctx.console_on.call_args_list,
                         [call("guest", "player.setangle z 90.000"), call("guest", "player.setangle x -2.454")])
        ctx.hold_key.assert_not_called()

    def test_driver_swap_keeps_the_same_climbing_side_in_view(self):
        ctx = Mock(failure=Failure)
        ride = mounts.Ride(ctx, 7)
        ride.agreed = views("1")
        with patch.object(mounts, "aim_at_horse"):
            ride.watch_from_flank("guest", swap=True)
            ride.agreed = views()
            ride.watch_from_flank("host", swap=True)
            ride.bank = True
            ride.watch_from_flank("host", swap=True)
        for name in checks.PLAYERS:
            ctx.place_before.assert_any_call(name, ride.agreed[name]["horse"]["form"], 350, bearing=245)
        ctx.place_before.assert_called_with("host", ride.agreed["host"]["horse"]["form"], 350, bearing=270)

    def test_wait_for_the_watchers_eye_to_settle_after_leaving_horse_camera(self):
        ctx = Mock(failure=Failure)

        def check(label, observe, timeout, **kwargs):
            self.assertFalse(observe())
            self.assertFalse(observe())
            return observe()

        ctx.wait_for.side_effect = check
        row = views()["host"]
        ctx.player_command.side_effect = [dict(row, eye=[-340, 20, z]) for z in (205, 140, 115, 115)]
        mounts.aim_at_horse(ctx, 7, "host", 130)
        self.assertEqual(ctx.console_on.call_args_list[-1], call("host", "player.setangle x -2.454"))

    def test_spawn_faces_down_the_measured_road_before_either_player_mounts(self):
        ctx = Mock()
        ctx.player_command.return_value = dict(actors=[])
        mounts.place_horse(ctx)
        self.assertEqual(ctx.console_on.call_args_list,
                         [call("host", "player.setangle z 80"), call("host", "player.placeatme 109E3D 1")])
        ctx.hold_key.assert_not_called()

    def test_horizontal_stop_keeps_the_distance_limits_on_the_bank(self):
        rows = views("1", True)
        rows["guest"]["horse"]["position"] = [10, 20, 18]
        self.assertTrue(checks.seat_problems(rows, "1", True))
        self.assertFalse(checks.seat_problems(rows, "1", True, horizontal=True))
        rows["guest"]["horse"]["position"][0] += 12
        self.assertTrue(checks.seat_problems(rows, "1", True, horizontal=True))

    def test_measured_jump_survives_a_later_harness_error(self):
        ctx = Mock(failure=Failure)
        with self.assertRaisesRegex(Failure, "M1 jump.*trace lost") as caught:
            with mounts.checked(mounts.Ride(ctx, 1)) as ride:
                ride.failures.append("M1 jump")
                raise OSError("trace lost")
        self.assertNotIsInstance(caught.exception, Inconclusive)
        self.assertIsInstance(caught.exception.__cause__, OSError)

    def test_a_crash_is_never_folded_into_an_earlier_jump(self):
        with self.assertRaises(GameCrash):
            with mounts.checked(mounts.Ride(Mock(failure=Failure), 1)) as ride:
                ride.failures.append("M1 jump")
                raise GameCrash("guest crashed")

    def test_free_horse_uses_the_flank_clear_of_the_recent_driver(self):
        # After both seats retired. The old guest spot put the host in the crosshair.
        row = views()["guest"]
        row["horse"].update(yaw=1.025, position=[18273, -46638, -164], form=99)
        row["riders"]["1"]["position"] = [18208, -46564, -178]
        row.update(first_person=True, target=99, ride_prompt=True)
        ctx = Mock()
        ctx.wait_for.side_effect = polls(1)
        # The checked placement can choose the next clear bearing, 20 degrees from the requested one.
        bearing = math.degrees(row["horse"]["yaw"]) + 90
        angle = math.radians(bearing + 20)
        x, y, z = row["horse"]["position"]
        point = [x + 130 * math.sin(angle), y + 130 * math.cos(angle)]
        row["riders"]["2"]["position"] = [*point, z]
        row["eye"] = [*point, -60]
        with patch.object(mounts, "read", return_value=row), patch.object(mounts, "key") as key:
            mounts.approach(ctx, 7, "guest")
        ctx.place_before.assert_called_once_with("guest", 99, 130, bearing=bearing, rise=100)
        self.assertFalse(any(".setpos" in command for (_, command), _ in ctx.console_on.call_args_list))
        key.assert_not_called()

    def test_before_recording_boarding_the_copy_must_finish_staging(self):
        rows = views()
        rows["guest"].update(target=rows["guest"]["horse"]["form"], ride_prompt=True)
        self.assertFalse(checks.approach_problems(rows, "guest"))
        rows["host"]["riders"]["2"]["root"] = [420, 20, 0]
        self.assertIn("root", checks.approach_problems(rows, "guest")[0])
        rows["guest"]["ride_prompt"] = False
        self.assertEqual(len(checks.approach_problems(rows, "guest")), 2)

    def test_each_game_uses_its_own_handles(self):
        for driver in ("1", "2"):
            for passenger in (False, True):
                self.assertFalse(checks.seat_problems(views(driver, passenger), driver, passenger))
        rows = views("1", True)
        rows["guest"]["horse"]["driver"] = rows["host"]["horse"]["driver"]
        self.assertTrue(checks.seat_problems(rows, "1", True))

    def test_passenger_cannot_take_controls_or_replace_the_driver(self):
        rows = views("1", True)
        rows["guest"]["horse"]["steering"] = True
        self.assertTrue(checks.seat_problems(rows, "1", True))
        rows = views("1", True)
        rows["host"]["riders"]["1"]["serial"] += 1
        self.assertTrue(checks.seat_problems(rows, "1", True))

    def test_a_rider_leans_with_its_horse_and_never_stands_beside_it(self):
        def problems(horse, rider):
            rows = views("1")
            for row in rows.values():
                row["horse"].update(position=horse, root=horse)
                row["riders"]["1"].update(position=rider, root=rider)
            return checks.seat_problems(rows, "1")
        # Both games as the horse stood across the bank's rock (20261223-180821).
        self.assertFalse(problems([18910.4, -46472.9, -96.6], [18824.7, -46525.7, -14.0]))
        for rider in ([75, 20, 0], [140, 20, 0], [10, 20, 0], [10, 20, 200]):
            self.assertIn("not in the saddle", " ".join(problems([10, 20, 0], rider)))

    def test_copy_must_really_follow_with_both_bindings(self):
        for key, value in (("position", [120, 20, 0]), ("root", [120, 20, 0]), ("pose", False), ("graph", False),
                           ("controller", False), ("installed", False), ("target", 0), ("rider", 0)):
            with self.subTest(key=key):
                rows = views("1", True)
                rows["host"]["riders"]["2"][key] = value
                self.assertTrue(checks.seat_problems(rows, "1", True))

    def test_no_exit_while_a_binding_reader_or_pair_survives(self):
        self.assertFalse(checks.seat_problems(views()))
        for key in ("interaction", "readers", "controller", "graph", "paired", "pending", "slot", "sit", "pose",
                    "installed", "rider", "target"):
            with self.subTest(key=key):
                rows = views()
                rows["guest"]["riders"]["1"][key] = 1
                self.assertTrue(checks.seat_problems(rows))

    def test_a_ride_waits_for_the_turned_horse_on_both_games(self):
        rows = views("2", True)
        rows["guest"]["horse"]["yaw"] = math.radians(-268)
        self.assertEqual(rides.horses_along(rows, 91), ["[host] horse faces 0, expected 91"])
        rows["host"]["horse"]["yaw"] = math.radians(90)
        self.assertFalse(rides.horses_along(rows, 91))

    def test_a_shared_snap_back_on_dismount_is_still_a_failure(self):
        stopped, free = views("2", True), views()
        free["guest"]["horse"].update(graph=8, played=120)
        self.assertFalse(checks.stop_problems(stopped, free))
        for row in free.values():
            row["horse"]["position"] = row["horse"]["root"] = [410, 20, 0]
        self.assertFalse(checks.release_problems(free))
        self.assertEqual(len(checks.stop_problems(stopped, free)), 2)

    def test_a_former_passenger_has_to_collide_again_before_the_next_ride(self):
        rows = views("1")
        rows["host"]["riders"]["2"]["collides"] = False
        self.assertIn("[host] guest rider collides=False", " ".join(checks.seat_problems(rows, "1")))

    def test_free_horse_needs_both_standing_copies_and_continued_guest_playback(self):
        free, later = views(), views()
        free["guest"]["horse"].update(graph=8, played=120)
        later["guest"]["horse"].update(graph=8, played=150)
        self.assertFalse(checks.release_problems(free))
        self.assertTrue(checks.release_problems(free, free))
        self.assertFalse(checks.release_problems(later, free))
        for key in ("graph", "handle"):
            with patch.dict(later["guest"]["horse"], {key: 99}):
                self.assertTrue(checks.release_problems(later, free))
        for who, player in (("guest", "1"), ("host", "2")):
            for key in ("position", "root"):
                with patch.dict(later[who]["riders"][player], {key: [10, 20, 90]}):
                    self.assertTrue(checks.release_problems(later, free))

    def test_a_landing_passenger_overlaps_the_horse_on_every_game_until_it_is_clear(self):
        for passenger, number in checks.PLAYERS.items():
            for solid in ("host", "guest"):
                rows = views()
                for row in rows.values():
                    row["riders"][number].update(combined_radii=57, passes_horse=True)
                self.assertFalse(checks.contact_problems(rows, passenger))
                rider = rows[solid]["riders"][number]
                rider["passes_horse"] = False
                self.assertIn(f"[{solid}] {passenger} at", " ".join(checks.contact_problems(rows, passenger)))
                self.assertIn("expected True", " ".join(checks.contact_problems(rows, passenger)))
                rider["position"] = [10, 80, 0]
                self.assertFalse(checks.contact_problems(rows, passenger))
                rider["passes_horse"] = True
                self.assertIn("expected False", " ".join(checks.contact_problems(rows, passenger)))

    def test_walking_clear_reenables_the_pair_and_keeps_the_drivers_horse_at_its_stop(self):
        before, after = views("1"), views("1")
        for row in after.values():
            row["riders"]["2"].update(combined_radii=57, passes_horse=False, position=[10, 80, 0])
        self.assertFalse(checks.walk_clear_problems(before, after, "guest"))
        after["host"]["riders"]["2"]["passes_horse"] = True
        after["guest"]["horse"]["position"] = [10, 35, 0]
        issues = " ".join(checks.walk_clear_problems(before, after, "guest"))
        self.assertIn("passes_horse=True", issues)
        self.assertIn("horse moved 15.0", issues)
        self.assertIn("need more than 57", issues)

    def test_after_both_land_the_host_has_to_leave_its_landing_spot(self):
        before, clear = views(), views()
        for rows, tick in ((before, 10), (clear, 11)):
            rows["guest"]["horse"].update(graph=1, played=tick)
        for row in clear.values():
            row["riders"]["1"].update(combined_radii=50, position=[-100, 20, 0], root=[-100, 20, 0], passes_horse=False)
        self.assertFalse(checks.walk_clear_problems(before, clear, "host"))
        clear["guest"]["riders"]["1"]["passes_horse"] = True
        self.assertIn("passes_horse=True", " ".join(checks.walk_clear_problems(before, clear, "host")))
        before["host"]["riders"]["1"]["position"] = [-90, 20, 0]
        self.assertIn("still beside the landing spot", " ".join(checks.walk_clear_problems(before, clear, "host")))

    def test_guest_driver_exit_reports_both_failures_from_the_last_sample(self):
        # Riverwood. Both riders on foot, no guest graph record.
        rows = views()
        rows["host"]["horse"]["paired"] = True
        rows["guest"]["horse"]["played"] = 0
        paired = "[host] horse still paired"
        playback = "[guest] missing horse playback: graph=None, tick=0"
        self.assertEqual(checks.release_problems(rows), [paired, playback])
        with patch.dict(rows["host"]["horse"], paired=False):
            self.assertEqual(checks.release_problems(rows), [playback])
        with patch.dict(rows["guest"]["horse"], graph=7, played=10):
            self.assertEqual(checks.release_problems(rows), [paired])

        ctx = Mock(failure=Failure)
        ctx.wait_for.side_effect = polls(POLLS)
        with patch.object(mounts, "read", side_effect=list(rows.values()) * POLLS) as read:
            with self.assertRaises(Failure) as caught:
                mounts.Ride(ctx, 42).expect("exit", checks.release_problems)
        self.assertEqual(str(caught.exception), f"Timed out after 15s: exit ({paired} | {playback})")
        self.assertEqual(caught.exception.verdict, "FAIL")
        self.assertEqual(read.call_count, 2 * POLLS)
        self.assertEqual(ctx.observe.call_args.kwargs["row"], rows)

    def test_copy_root_is_compared_with_the_owners_position(self):
        rows = views()
        rows["guest"]["horse"].update(graph=8, played=120)
        rows["host"]["riders"]["1"]["root"] = [10, 20, 90]
        self.assertFalse(checks.release_problems(rows))
        rows["guest"]["riders"]["1"]["root"] = [10, 20, 90]
        self.assertTrue(checks.release_problems(rows))

    def test_controllers_on_either_root_even_without_a_link(self):
        rows = views("2", True)
        passenger = rows["host"]["riders"]["1"]
        passenger["first_controllers"] = 1
        self.assertFalse(checks.seat_problems(rows, "2", True))
        passenger["third_controllers"] = 2
        self.assertTrue(checks.seat_problems(rows, "2", True))
        for root in ("third_controllers", "first_controllers"):
            rows = views()
            rows["host"]["riders"]["1"][root] = 1
            self.assertTrue(checks.seat_problems(rows))

    def test_a_zero_handle_is_unresolved_and_a_new_live_handle_is_a_replacement(self):
        rows = views("2", True)
        before = checks.identities(rows)
        copy = rows["host"]["riders"]["2"]
        for field in ("life", "handle"):
            with self.subTest(field=field), patch.dict(copy, {field: 0}):
                self.assertFalse(checks.replacements(before, rows))
                self.assertTrue(checks.seat_problems(rows, "2", True))
                copy[field] = 99
                self.assertIn(f"[host] guest {field}", checks.replacements(before, rows)[0])

    def test_replacement_and_different_world(self):
        rows = views()
        before = checks.identities(rows)
        rows["guest"]["horse"]["handle"] += 20
        self.assertNotEqual(before, checks.identities(rows))
        rows["host"]["world"] += 1
        self.assertTrue(checks.seat_problems(rows))


class Stable:
    """Both games' readings of one horse. Each key press changes who sits where, and nothing else does."""

    def __init__(self, ctx, *, solo=False):
        self.ctx, self.solo = ctx, solo
        self.driver, self.aboard = None, []
        self.at = [3776.0, -12595.0, 0.0]
        self.heading = 0.0
        self.away = dict.fromkeys(checks.PLAYERS, 300)
        self.tick = count(1)
        self.presses, self.films = [], []
        self.unreadable = self.broken = None
        ctx.wait_for.side_effect = polls(POLLS)
        ctx.place_before.side_effect = lambda who, form, gap, **kw: self.away.update({who: gap})
        ctx.clear_way.side_effect = lambda who, bearings, distance: bearings[0]
        ctx.game.side_effect = lambda who: who
        ctx.console_on.side_effect = self.console
        ctx.graph_stream.side_effect = lambda who, request: dict(actors=[
            dict(session_id=7, form=self.horse(who), role="owner" if who == (self.driver or "host") else "copy")])
        ctx.check_desync.return_value = []
        ctx.together.side_effect = lambda lanes, sync: [lane() for lane in lanes]

    def console(self, who, line):
        if line.startswith(f"{self.horse(who):08X}.setangle z "):
            self.heading = float(line.split()[-1])

    def horse(self, who):
        return 0xFF001122 if self.solo and who == "host" else int(checks.PLAYERS[who]) * 100

    def read(self, ctx, who, subject):
        if self.unreadable == who:
            raise Inconclusive("mount status unavailable")
        row = views(checks.PLAYERS.get(self.driver), passenger=len(self.aboard) == 2)[who]
        row["horse"].update(form=self.horse(who), position=[*self.at], root=[*self.at], yaw=math.radians(self.heading), graph=7, played=next(self.tick))
        for player, number in checks.PLAYERS.items():
            off = 0 if player in self.aboard else self.away[player]
            at = [self.at[0] + off, self.at[1], self.at[2] + (SADDLE if player in self.aboard else 0)]
            row["riders"][number].update(position=at, root=at, combined_radii=50,
                                         passes_horse=player not in self.aboard and off <= 50)
        free = who not in self.aboard
        row.update(eye=[0, 0, 70], first_person=free, ride_prompt=free, target=self.horse(who) if free else 0)
        if self.solo and who == "host" and self.driver == "host":
            row["riders"]["1"].update(adopted=True, installed=False, graph=False, controller=False)
        if self.broken:
            self.broken(who, row)
        return row

    def key(self, ctx, who, button, seconds):
        self.presses.append((who, button))
        if button == "w":
            self.at[0] -= 400
        elif button != "e":
            self.away[who] = 100
        elif who not in self.aboard:
            self.aboard.append(who)
            self.driver = self.driver or who
        else:
            leaving = [*self.aboard] if who == self.driver else [who]
            self.away.update(dict.fromkeys(leaving, 20))
            self.aboard = [player for player in self.aboard if player not in leaving]
            self.driver = self.driver if self.aboard else None
        return 20000

    def forward(self, ctx, who, bearing, distance, seconds):
        self.presses.append((who, "forward"))
        way = math.radians(bearing)
        self.at[:2] = self.at[0] + distance * math.sin(way), self.at[1] + distance * math.cos(way)

    def world(self, ctx, who):
        def actor(**row):
            return dict(role=row.pop("role", "own"), placement=row)

        riders = {str(int(checks.PLAYERS[who]) * 100 + int(number)): actor(riding=player in self.aboard)
                  for player, number in checks.PLAYERS.items()}
        horse = actor(role="own" if who == "host" else "copy", ridden=bool(self.aboard))
        return {str(self.horse(who)): horse, **riders}

    @contextmanager
    def film(self, ride, section, *players, **kwargs):
        self.films.append((section, *players))
        ride.recording = Mock()
        try:
            yield
        finally:
            ride.recording = None

    @contextmanager
    def play(self):
        tick = count()
        with (patch.multiple(mounts, read=self.read, key=self.key, forward=self.forward, world=self.world,
                             watch_ride=self.film, connect=DEFAULT, place_horse=DEFAULT,
                             shared_horse=Mock(return_value=7), monotonic=lambda: next(tick) * 0.2),
              patch.object(mounts.population, "fresh") as self.fresh,
              patch.object(mounts.Ride, "trace_riders", lambda ride, section: self.film(ride, section)),
              patch.object(mounts.Ride, "expect_strides") as self.strides):
            yield


class Rides(unittest.TestCase):
    """The scenarios themselves, over games which answer as the recorded ones did."""

    ROUND_ONE = [("host", "e"), ("guest", "e"), ("host", "w"), ("guest", "e"), ("guest", "d"), ("host", "e"),
                 ("guest", "e"), ("host", "e")]
    FILMS = [("M1-driver", "host"), ("M2-passenger", "guest"), ("W1-host",), ("M3-passenger", "guest"),
             ("M4-driver", "host"), ("M5-driver", "guest"), ("M6-passenger", "host"), ("W2-guest",)]

    def setUp(self):
        self.ctx = Mock(failure=Failure, cleanup_errors=[])
        self.stable = Stable(self.ctx)

    def test_both_drivers_swap_and_the_second_ride_ends_in_another_cell(self):
        with self.stable.play():
            native_mounts.run(self.ctx)
        self.stable.fresh.assert_called_once_with(self.ctx, "WhiterunWatchtowerExterior")
        self.assertEqual(self.stable.presses, [*self.ROUND_ONE, ("guest", "forward"), ("guest", "e"), ("host", "s")])
        self.assertEqual(self.stable.films, [*self.FILMS, ("M7-both", "guest", "host")])
        self.assertEqual([c.args[0] for c in self.stable.strides.call_args_list], ["host", "guest"])
        self.assertEqual(self.ctx.expect.call_args_list, [call("horse", "agree")] * 2)
        # The bearing of the shortest route, on the guest's own horse.
        self.ctx.console_on.assert_any_call("guest", "000000C8.setangle z 0")

    def test_the_bank_keeps_both_drives_and_stops_before_an_exit_from_a_bobbing_horse(self):
        with self.stable.play():
            native_mounts.bank(self.ctx)
        self.stable.fresh.assert_called_once_with(self.ctx, "Riverwood")
        self.assertEqual(self.stable.presses, [*self.ROUND_ONE, ("guest", "w")])
        self.assertEqual(self.stable.films, self.FILMS)
        self.ctx.clear_way.assert_not_called()

    def test_the_guest_joins_a_host_already_riding(self):
        stable = Stable(self.ctx, solo=True)
        horse = dict(form=0xFF001122, handle=100)

        def board(ctx):
            stable.key(ctx, "host", "e", 0)
            return mounts.SoloHorse(ctx, horse, Mock())

        with stable.play(), patch.object(native_mounted_join, "solo_horse", board), \
                patch.object(mounts.SoloHorse, "board"), patch.object(mounts.SoloHorse, "expect_seated"):
            native_mounted_join.run(self.ctx)
            self.assertEqual(stable.presses[1:], [("guest", "e"), ("host", "w"), ("guest", "e"), ("host", "e")])
            self.assertEqual(stable.films, [("M2-passenger", "guest"), ("W1-host",), ("M3-passenger", "guest"),
                                            ("M4-driver", "host")])

            stable.key(self.ctx, "host", "e", 0)
            horse["handle"] = 99
            with mounts.SoloHorse(self.ctx, horse, Mock()).guest_joins() as ride:
                with self.assertRaisesRegex(Failure, "host horse handle"):
                    ride.expect_driver("host")

    def ride(self):
        ride = mounts.Ride(self.ctx, 7)
        ride.expect_free()
        return ride

    def seat_both(self, ride, driver, passenger):
        for who in (driver, passenger):
            with ride.getting_on(who):
                ride.press_activate(who)
                ride.expect_driver(who) if who == driver else ride.expect_passenger(who)

    def test_a_seat_that_never_shows_is_one_press_and_a_failure(self):
        def unseated(who, row):
            if who == "guest":
                row["riders"]["1"]["pose"] = False

        with self.stable.play():
            ride = self.ride()
            with self.assertRaisesRegex(Failure, "guest.*host rider pose=False") as caught:
                with ride.getting_on("host"):
                    ride.press_activate("host")
                    self.stable.broken = unseated
                    ride.expect_driver("host")
        self.assertEqual(caught.exception.verdict, "FAIL")
        self.assertEqual(self.stable.presses, [("host", "e")])

    def test_a_lost_reading_is_inconclusive_and_a_crash_stays_a_crash(self):
        with self.stable.play():
            ride = self.ride()
            self.stable.unreadable = "guest"
            with self.assertRaises(Inconclusive):
                ride.expect_free()
            self.stable.unreadable = None
            self.stable.broken = lambda who, row: row.pop("riders")
            with self.assertRaises(Inconclusive):
                ride.expect_free()
            self.ctx.wait_for.side_effect = GameCrash("host crashed")
            with self.assertRaises(GameCrash):
                ride.expect_free()

    def test_a_replaced_seat_or_a_horse_that_jumps_on_release_cannot_settle(self):
        def replaced(who, row):
            row["riders"]["2"]["serial"] += 1

        with self.stable.play():
            ride = self.ride()
            self.seat_both(ride, "guest", "host")
            self.stable.broken = replaced
            with self.assertRaisesRegex(Failure, "rider 2 seat replaced"):
                ride.expect_passenger("host")
            self.stable.broken = None
            with ride.driving("guest"):
                ride.drive("guest")
                ride.expect_stopped("guest")
            with ride.getting_off("guest"):
                ride.press_activate("guest")
                self.stable.at[0] += 400
                with self.assertRaisesRegex(Failure, "horse moved on dismount"):
                    ride.turn_to_saddle("guest")

    def test_the_former_driver_turns_only_once_it_stands(self):
        with self.stable.play():
            ride = self.ride()
            self.seat_both(ride, "guest", "host")
            ride.stopped = ride.agreed
            for field, value in (("paired", True), ("grounded", False), ("changing", True), ("sit", 4),
                                 ("interaction", True)):
                rows = views()
                rows["guest"]["riders"]["2"][field] = value
                self.assertFalse(checks.guest_can_turn(rows["guest"]))
            rows = views()
            rows["guest"]["mount_camera"] = True
            self.assertFalse(checks.guest_can_turn(rows["guest"]))
            with ride.getting_off("guest"):
                ride.press_activate("guest")
                self.ctx.console_on.reset_mock()
                # The passenger is still landing and the camera still behind the horse.
                self.stable.broken = lambda who, row: row["riders"]["1"].update(sit=3)
                ride.turn_to_saddle("guest")
        self.ctx.console_on.assert_called_once_with("guest", "player.setangle z 270.000")

    def test_a_short_ride_and_the_old_cell_both_fail(self):
        with self.stable.play():
            ride = self.ride()
            self.seat_both(ride, "guest", "host")
            with ride.driving("guest"):
                with self.assertRaisesRegex(Failure, "host.*rode 0.0 units.*guest.*rode 0.0 units"):
                    ride.expect_stopped("guest")
                ride.drive("guest")
                ride.expect_stopped("guest")
            with self.assertRaisesRegex(Failure, "host.*still in exterior grid.*guest.*still in exterior grid"):
                ride.expect_border_crossed()

    def test_a_blocked_border_is_setup_and_a_crash_is_never_another_route(self):
        with self.stable.play():
            ride = self.ride()
            self.ctx.clear_way.side_effect = Failure("tree")
            with self.assertRaises(Inconclusive):
                ride.face_border("guest")
            self.assertEqual(self.ctx.clear_way.call_count, 8)
            self.ctx.clear_way.side_effect = GameCrash("crash")
            with self.assertRaises(GameCrash):
                ride.face_border("guest")
            self.assertEqual(self.ctx.clear_way.call_count, 9)
        self.assertEqual(self.ctx.console_on.call_count, 0)

    def test_the_horse_must_be_the_hosts_again_on_both_games(self):
        with self.stable.play():
            ride = self.ride()
            self.seat_both(ride, "guest", "host")
            ride.expect_games_agree("guest")
            with self.assertRaisesRegex(Failure, "writer"):
                ride.expect_games_agree("host")
            ride.stopped = ride.agreed
            with ride.getting_off("guest"):
                ride.press_activate("guest")
                ride.expect_everyone_off()
            ride.expect_returned_to_host()
            self.stable.driver = "guest"
            with self.assertRaisesRegex(Failure, "host.*writer.*guest.*writer"):
                ride.expect_returned_to_host()

    def test_a_desync_of_either_ridden_actor_fails(self):
        self.ctx.check_desync.return_value = ["cow [host 00000042, sid 17]", "horse [host 00000064, sid 7]"]
        with self.stable.play():
            ride = self.ride()
            with ride.getting_on("host"):
                ride.press_activate("host")
                ride.expect_driver("host")
            with self.assertRaisesRegex(Failure, "sid 7") as caught:
                ride.expect_games_agree("host")
        self.assertNotIn("cow", str(caught.exception))

    def test_lanes_keep_the_strongest_verdict(self):
        ride = mounts.Ride(self.ctx, 7)

        def lane(error):
            return Mock(side_effect=error)

        for errors, expected in (((Inconclusive("gap"), Failure("slid")), "FAIL"),
                                 ((Inconclusive("gap"), None), "INCONCLUSIVE")):
            with self.assertRaises(TestFailure) as caught:
                ride.together(*map(lane, errors))
            self.assertEqual(caught.exception.verdict, expected)
        with self.assertRaises(GameCrash):
            ride.together(lane(Failure("slid")), lane(GameCrash("crash")))

    def test_the_guest_looks_back_at_the_landed_host(self):
        ride = mounts.Ride(self.ctx, 7)
        ride.agreed = views()
        guest = ride.agreed["guest"]
        guest["eye"] = [100, 20, 70]
        guest["riders"]["1"]["position"] = [-100, 20, 0]
        ride.look_at_host()
        self.assertEqual(self.ctx.console_on.call_args_list,
                         [call("guest", "player.setangle z 270.000"), call("guest", "player.setangle x -0.000")])
        self.ctx.place_before.assert_not_called()

    def test_the_watcher_needs_strides_from_a_seated_pair(self):
        def watch(frames, **rider):
            frames = iter(frames)

            def read(ctx, who, subject):
                row = views("1", True)[who]
                frame = next(frames, dict(feet={}))
                at = frame.get("root", [0, 0, 0])
                row["horse"].update(frame, position=at, root=at, handle=200, life=5)
                for player in row["riders"].values():
                    player.update(position=[*at[:2], at[2] + SADDLE], root=[*at[:2], at[2] + SADDLE])
                row["riders"]["1"].update(rider)
                return row

            ride = mounts.Ride(self.ctx, 7)
            ride.start = views("1", True)
            self.ctx.wait_for.side_effect = polls(POLLS)
            with patch.object(mounts, "read", read):
                ride.expect_strides("host", 5)

        watch(walk())
        with self.assertRaisesRegex(Failure, "strides"):
            watch(walk(rigid=True))
        with self.assertRaisesRegex(Failure, "seat replaced"):
            watch(walk(), serial=999)


def walk(rigid=False):
    samples = []
    for i in range(6):
        x = 35 * i
        span = 50 if rigid else 50 + 25 * (i % 2)
        feet = {"HorseLFrontHoof": [x, 0, 0],
                "HorseFrontRLegFrontHoof": [x + span * math.cos(i), span * math.sin(i), 0]}
        samples.append(dict(handle=100, life=6, graph=8, played=550 + i * 40, root=[x, 0, 0], feet=feet))
    return samples


class RenderedGait(unittest.TestCase):
    def test_rigid_rotation_and_translation_do_not_count(self):
        self.assertTrue(checks.strides(walk()))
        self.assertFalse(checks.strides(walk(rigid=True)))

    def test_advancing_graph_with_no_visible_hoof_pair_does_not_count(self):
        for feet in ({}, {"HorseLFrontHoof": [1, 0, 0]}):
            self.assertFalse(checks.strides([dict(s, feet=feet) for s in walk()]))

    def test_graph_progress_and_continuity_are_required(self):
        self.assertFalse(checks.strides([dict(s, played=550) for s in walk()]))
        for key, value in (("graph", 9), ("handle", 101), ("life", 7), ("root", [400, 0, 0]), ("played", 1)):
            with self.subTest(key=key):
                samples = walk()
                samples[2][key] = value
                self.assertFalse(checks.strides(samples))


def exit_samples(before, paths):
    """The two games have different form numbers. Times are microseconds from a shared origin."""
    bodies, events = {}, {}
    for who, row in before.items():
        rider = row["riders"]["2"]
        form = rider["form"]
        bodies[who] = [dict(t=10000 + 16000 * i, id=form, owner=2, subject=42, actor_life=rider["life"],
                            world=row["world"], flags_3d=0, pelvis=[10, 20, z], camera=10 if not i else 0,
                            position_3d=[10, 20, z - (71 if i else 0)]) for i, z in enumerate(paths[who])]
        events[who] = [dict(kind="pos", actor=form, f=i, t=b["t"], sit=3 if i == 0 else 0,
                            pos=[10, 20, 0 if i < 3 else -72], controller={"filter": 30 | (1 << 15) if i < 3 else 30})
                       for i, b in enumerate(bodies[who])]
        horse = row["horse"]
        events[who].extend(dict(kind="pos", actor=horse["form"], f=i, t=b["t"], pos=horse["position"],
                                controller={"filter": 30, "at": horse["position"]})
                           for i, b in enumerate(bodies[who]))
        events[who].append(dict(kind="clips", actor=form, t=26000, clips=["HorseExit"]))
    return bodies, events


class DismountChecks(unittest.TestCase):
    def setUp(self):
        self.before = views("1", True)
        self.path = [110, 105, 98, 82, 65, 48, 43]
        self.bodies, self.events = exit_samples(self.before, dict.fromkeys(checks.PLAYERS, self.path))

    def review(self):
        return rider_motion(self.before, ["guest"], self.bodies, self.events, 20000)

    def test_release_note_keeps_the_horse_filter_and_passenger_velocity_on_the_same_frames(self):
        self.assertIn("[guest] passenger release details unavailable", self.review().notes)
        rider, horse = self.before["guest"]["riders"]["2"], self.before["guest"]["horse"]
        for row in self.events["guest"]:
            if row["kind"] != "pos":
                continue
            if row["actor"] == horse["form"] and row["f"] == 0:
                row["controller"]["filter"] |= 0x8000
            if row["actor"] == rider["form"] and row["f"] in (1, 2):
                row["controller"].update(flags=0x40200200, step=[0, 0, -18.54 if row["f"] == 1 else 110.6])
        report = self.review()
        self.assertIn("[guest] passenger release at +0.006s, horse collision off -> on, "
                      "flag 0x200 set, vertical speed -18.5 -> +110.6", report.notes)
        self.assertFalse(report.failures)
        self.assertFalse(report.missing)

    def test_passenger_shoving_a_stopped_horse_fails_even_if_it_moves_back(self):
        horse = self.before["host"]["horse"]
        samples = [e for e in self.events["host"] if e["actor"] == horse["form"]]
        samples[2]["pos"] = [10, 20, 8.4]  # A brief lift during the driver's exit.
        self.assertFalse(self.review().failures)
        samples[2]["pos"] = [10, 27.8, 0]  # Smaller shove of the horse copy in the paired exit.
        self.assertIn("7.8 units sideways", " ".join(self.review().failures))
        samples[2]["pos"] = [10, 47, 0]
        self.assertIn("[host] horse moved 27.0", " ".join(self.review().failures))
        self.before = views("2", True)
        self.assertFalse(self.review().failures)  # No passenger in this trace.
        self.before = views("1", True)
        self.events["host"].remove(samples[2])
        self.assertIn("[host] horse", " ".join(self.review().missing))

    def test_a_horse_that_settled_before_the_press_is_measured_from_the_press(self):
        # 8.8 units from the section's view, 0.2 after the press.
        horse = self.before["host"]["horse"]
        samples = [e for e in self.events["host"] if e["actor"] == horse["form"]]
        settled = dict(samples[0], t=19000, f=-1, pos=[horse["position"][0], horse["position"][1] + 8.8, 0])
        self.events["host"].insert(0, settled)
        for row in samples:
            row["pos"] = list(settled["pos"])
        self.assertFalse(self.review().failures)
        samples[2]["pos"] = [settled["pos"][0], settled["pos"][1] + 7.8, 0]
        self.assertIn("7.8 units sideways", " ".join(self.review().failures))

    def test_passenger_cannot_walk_on_the_horse_on_the_other_game(self):
        first_free = self.events["host"][1]
        first_free["controller"] = {"filter": 30}
        self.events["host"][2]["controller"] = {"filter": 30}
        self.assertIn("[host] guest copy collides over the saddle", " ".join(self.review().failures))
        first_free["controller"] = {"filter": 33}
        self.assertIn("capsule", " ".join(self.review().missing))
        first_free.pop("controller")
        self.assertIn("capsule", " ".join(self.review().missing))

    def test_two_capsules_must_be_solid_on_the_same_frame_to_push_each_other(self):
        # M7. For one frame the horse, instead of the copy, had collision off.
        events = self.events["host"]
        events[1]["controller"]["filter"] = 30
        horse = self.before["host"]["horse"]["form"]
        frame = next(row for row in events if row["actor"] == horse and row["f"] == events[1]["f"])
        frame["controller"]["filter"] |= 0x8000
        self.assertFalse(self.review().failures)
        self.assertFalse(self.review().missing)
        frame.pop("controller")
        self.assertIn("horse capsule", " ".join(self.review().missing))

    def test_one_filter_change_is_reported_on_either_side_of_a_sit_change(self):
        # M3 and M7 both show the capsule coming on for one sample, sometimes still in sit 3.
        for sit in (0, 3):
            first, following = self.events["host"][1:3]
            first.update(sit=sit, controller={"filter": 30})
            following.update(sit=3, controller={"filter": 30 | 0x8000})
            report = self.review()
            self.assertFalse(report.failures)
            self.assertIn("both capsules solid", " ".join(report.notes))
            following["controller"]["filter"] = 30
            self.assertIn("collides over the saddle", " ".join(self.review().failures))

    def test_jump_and_drift_have_the_same_landing_as_a_good_dismount(self):
        self.before = views("2")
        for copy, jump, extra in (([110, 110] + self.path, False, 0),
                                  ([110, 105, 49, 48, 43], True, 0),
                                  ([110, 125, 145, 121, 95, 71, 43], False, 35)):
            with self.subTest(copy=copy):
                self.bodies, self.events = exit_samples(self.before, {"host": copy, "guest": self.path})
                result = self.review()
                self.assertFalse(result.missing)
                self.assertEqual(bool(result.failures), jump)
                if jump:
                    self.assertIn("[host] guest pelvis step 56.0", result.failures[0])
                self.assertIn(f"height outside owner range {extra:+.1f}", " ".join(result.notes))

    def test_horizontal_range_and_missing_evidence(self):
        self.bodies["host"][2]["pelvis"][0] += 20
        self.assertIn("distance outside owner range +20.0", " ".join(self.review().notes))
        self.bodies["guest"].clear()
        self.assertTrue(self.review().missing)
        with self.assertRaises(ValueError):
            range_excess([1], [])

    def test_late_snap_cannot_hide_the_initial_lift(self):
        # M7 in Riverwood. The rider goes up and back, then snaps much farther at release.
        copy = [110, 186, 110, 98, 82, 65, 48, 43]
        self.bodies, self.events = exit_samples(self.before, {"host": copy, "guest": self.path})
        self.bodies["host"][-2]["pelvis"][0] += 990
        jumps = [issue for issue in self.review().failures if "pelvis step" in issue]
        self.assertEqual(len(jumps), 4)
        self.assertIn("height +76.0", jumps[0])
        self.assertIn("height -76.0", jumps[1])
        self.assertIn("pelvis step 990", jumps[2])
        self.assertIn("pelvis step 990", jumps[3])

    def test_shared_rise_above_the_seat_fails_even_when_both_paths_agree(self):
        # M7 at 03:06 with the roles reversed. Sample both rises, then give them the same landing.
        paths = {"guest": [0, 4.9, 14.9, 28.5, 43.6, 56, 60.1, 49.9, 36, 19.2, -0.3, -21.8, -44.3, -64.6],
                 "host": [0, 4.9, 14.3, 29, 43.2, 55, 58.4, 50.5, 38.6, 19, 0, -22, -44, -64.6]}
        self.bodies, self.events = exit_samples(self.before, paths)
        self.both_get_off()
        report = rider_motion(self.before, ["host", "guest"], self.bodies, self.events, 20000)
        self.assertFalse(report.missing)
        self.assertEqual(len(report.failures), 2)
        self.assertIn("[host] guest passenger rose 58.4", report.failures[0])
        self.assertIn("[guest] guest passenger rose 60.1", report.failures[1])

    def test_a_hidden_seat_cannot_establish_the_passengers_starting_height(self):
        self.bodies["guest"][0]["flags_3d"] = 1 << 20
        self.assertIn("no visible passenger seat", " ".join(self.review().missing))

    def test_a_half_rise_is_smaller_than_a_single_jump(self):
        for who in checks.PLAYERS:
            self.bodies[who][1]["pelvis"][2] = 125
        report = self.review()
        self.assertEqual(len(report.failures), 2)
        self.assertIn("passenger rose 15.0", report.failures[0])

    def test_passenger_cannot_land_still_crouched_or_in_the_mount_camera(self):
        self.bodies["host"][-1]["position_3d"] = self.bodies["host"][-1]["pelvis"].copy()
        for row in self.bodies["guest"]:
            row["camera"] = 10
        self.bodies["guest"][-1]["t"] += 1_000_000
        report = self.review()
        self.assertIn("[host] guest pelvis still at seat height", " ".join(report.failures))
        self.assertIn("[guest] guest camera", " ".join(report.failures))

    def test_a_camera_switch_back_to_the_horse_is_different_from_missing_camera_data(self):
        frame = self.bodies["guest"][-2]
        frame["camera"] = 10
        self.assertIn("camera", " ".join(self.review().failures))
        del frame["camera"]
        result = self.review()
        self.assertFalse(result.failures)
        self.assertIn("camera", " ".join(result.missing))

    def test_hidden_passenger_at_the_start_of_the_slide_cannot_prove_a_clean_release(self):
        self.bodies["guest"][2]["flags_3d"] = 1 << 20
        self.assertIn("passenger hidden near seat", " ".join(self.review().missing))
        self.both_get_off()
        self.bodies["host"][2].update(flags_3d=1 << 20, camera=6)
        report = rider_motion(self.before, ["host", "guest"], self.bodies, self.events, 20000)
        self.assertIn("[host] guest passenger hidden near seat", " ".join(report.missing))

    def test_missing_subject_leaves_the_other_screen_measurable(self):
        del self.bodies["host"][2]["subject"]
        self.bodies["guest"][2]["pelvis"][2] += 76
        result = self.review()
        self.assertIn("[host] guest body identity", result.missing[0])
        self.assertIn("[guest] guest pelvis step", result.failures[0])

    def test_a_culled_skeleton_cannot_prove_a_visible_jump(self):
        frame = self.bodies["host"][1]
        frame.update(flags_3d=1 << 20, pelvis=[490, 50, 0])
        report = self.review()
        self.assertFalse(report.failures)
        self.assertIn("off screen", report.missing[0])
        self.assertIn("unverified", " ".join(report.notes))

    def test_a_gap_breaks_the_lift_and_a_flash_cannot_hide_its_typical_height(self):
        visible = [(0, 10), (1, 20), (4, 40), (5, 60), (6, 70)]
        self.assertEqual(above_saddle(visible, [100, 200, 165, 170, 1000], 100, 15), (40, 70, 70))
        self.assertIsNone(above_saddle(visible, [100, 200, 165, 100, 80], 100, 15))

    def test_a_sustained_float_fails_even_without_a_release_jump(self):
        # M7. Two bad owner frames must not raise the reference through the whole exit.
        owner = [110, 186, 186, 110] + [90] * 23
        copy = [110, 138, 172] + [172] * 21 + [146, 117, 90]
        self.bodies, self.events = exit_samples(self.before, {"host": copy, "guest": owner})
        result = self.review()
        self.assertIn("[host] guest above owner peak", " ".join(result.failures))
        self.assertNotIn("[host] guest pelvis step", " ".join(result.failures))
        self.bodies["host"][12]["flags_3d"] = 1 << 20
        self.assertNotIn("[host] guest above owner peak", " ".join(self.review().failures))

    def test_hidden_frame_after_standing_leaves_the_release_unverified(self):
        self.bodies["host"][2]["flags_3d"] = 1 << 20
        self.assertIn("off screen", " ".join(self.review().missing))

    def both_get_off(self):
        for who, row in self.before.items():
            for b in self.bodies[who]:
                b["position"] = b["pelvis"].copy()
                b["camera"] = 10 if b["t"] < 90000 else 0
            self.bodies[who] += [dict(b, id=row["riders"]["1"]["form"], owner=1, subject=43)
                                 for b in self.bodies[who]]
            self.events[who] += [dict(e, actor=row["riders"]["1"]["form"])
                                 for e in self.events[who] if e["actor"] == row["riders"]["2"]["form"]]

    def test_both_getting_off_checks_the_horse_and_hidden_landing_after_first_person_returns(self):
        self.both_get_off()
        row = self.bodies["host"][5]
        row.update(flags_3d=1 << 20, camera=6)

        def review():
            return rider_motion(self.before, ["host", "guest"], self.bodies, self.events, 20000)

        result = review()
        self.assertFalse(result.missing or result.failures)
        self.assertIn("first person", " ".join(result.notes))
        with patch.dict(row, camera=10):
            self.assertIn("off screen", " ".join(review().missing))
        with patch.dict(row, position=[90, 20, 48]):
            self.assertIn("actor step", " ".join(review().failures))
        with patch.dict(self.bodies["host"][1], flags_3d=1 << 20, camera=0):
            self.assertIn("off screen", " ".join(review().missing))
        with patch.dict(self.bodies["host"][6], flags_3d=1 << 20, position=[10, 20, 58]):
            hidden = review()
            self.assertIn("hidden landing 15.0", " ".join(hidden.failures))
            self.assertIn("final passenger pose hidden", " ".join(hidden.missing))
        horse = self.before["guest"]["horse"]["form"]
        next(e for e in self.events["guest"] if e["actor"] == horse and e["t"] > 20000)["pos"] = [10, 47, 0]
        self.assertIn("[guest] horse moved", " ".join(review().failures))

    def test_a_driver_needs_an_exit_clip_on_the_copy_too(self):
        self.before = views("2", True)
        for clip in ("Idle", "FurnitureExit", "HorseDismountInstant"):
            self.events["host"][-1]["clips"] = [clip]
            self.assertIn("[host] guest driver exit", " ".join(self.review().missing))
        self.before = views("1", True)
        self.assertFalse(self.review().missing)

    def test_only_the_first_move_to_the_owners_climb_mark_is_native(self):
        for screen in checks.PLAYERS:
            for i, frame in enumerate(self.bodies[screen]):
                x = 193 if i == 0 else 0
                frame.update(pelvis=[x, 0, 72], position_3d=[x, 0, 0])
            for entry in self.events[screen][:-1]:
                entry["sit"] = 0 if entry["f"] == 0 else 2 if entry["f"] < 5 else 3
            self.events[screen][-1]["clips"] = ["HorseEnter"]

        def board():
            return rider_motion(self.before, ["guest"], self.bodies, self.events, 20000, boarding="driver")

        self.assertFalse(board().failures or board().missing)
        # On a slope the copy stands on its feet. The owner in first person does not.
        with patch.dict(self.bodies["host"][0], position_3d=[193, 0, -22], pelvis=[193, 0, 50]):
            self.assertFalse(board().failures)
        with patch.dict(self.bodies["host"][0], position_3d=[193, 0, -35], pelvis=[193, 0, 37]):
            self.assertIn("[host] guest pelvis step", " ".join(board().failures))
        with patch.dict(self.bodies["host"][1], position_3d=[50, 0, 0]):
            self.assertIn("[host] guest pelvis step", " ".join(board().failures))
        with patch.dict(self.bodies["host"][1], pelvis=[0, 0, 143]):
            self.assertIn("height +71", " ".join(board().failures))
        self.bodies["host"][4].update(pelvis=[193, 0, 72], position_3d=[193, 0, 0])
        self.assertEqual(len(board().failures), 2)

    def test_sitting_down_lifts_the_driver_onto_the_horses_controller_once(self):
        horse = self.before["guest"]["horse"]
        for entries in self.events.values():
            for entry in entries[:-1]:
                entry["sit"] = 0 if entry["f"] == 0 else 2 if entry["f"] < 5 else 3
            entries[-1]["clips"] = ["HorseEnter"]

        def board(seated=5, lift=45, screen="guest"):
            for who, frames in self.bodies.items():
                for i, frame in enumerate(frames):
                    frame["pelvis"] = [10, 20, 72 + 47 * (who == screen and i >= seated)]
            for entry in self.events["guest"]:
                if entry.get("actor") == horse["form"]:
                    entry["controller"]["at"] = [10, 20, lift]
            return " ".join(rider_motion(self.before, ["guest"], self.bodies, self.events, 20000, boarding="driver").failures)

        self.assertEqual(board(), "")
        self.assertIn("[guest] guest pelvis step 47.0", board(lift=30))
        self.assertIn("[guest] guest pelvis step 47.0", board(seated=4))
        self.assertIn("[host] guest pelvis step 47.0", board(screen="host"))

    def test_instant_seat_allowance_is_only_for_a_passenger_getting_on(self):
        for screen in checks.PLAYERS:
            self.bodies[screen][0]["pelvis"][2] -= 170
            entries = self.events[screen]
            for row in entries[:-1]:
                row["sit"] = 0 if row["f"] == 0 else 3
            entries[-1]["clips"] = ["HorseEnterInstant"]

        def board(role):
            return rider_motion(self.before, ["guest"], self.bodies, self.events, 20000, boarding=role)

        self.assertFalse(board("passenger").failures or board("passenger").missing)
        self.assertIn("pelvis step", board("driver").failures[0])
        self.assertIn("climb", board("driver").missing[0])
        self.events["host"][-1]["clips"] = ["HorseEnter"]
        self.assertIn("climbing", board("passenger").failures[0])
        self.bodies["guest"][4]["pelvis"][2] += 150
        self.assertIn("[guest] guest pelvis step", " ".join(board("passenger").failures))

    def test_mismatched_life_replacement_and_gap_are_not_clean(self):
        frame = self.bodies["host"][2]
        for field in ("actor_life", "world", "owner"):
            with patch.dict(frame, {field: 91}):
                self.assertIn("identity", self.review().missing[0])
        with patch.dict(frame, registration=42):
            self.assertIn("replaced", self.review().failures[0])
        with patch.dict(frame, pelvis=None):
            self.assertIn("incomplete", self.review().missing[0])
        self.events["host"].pop(1)
        self.assertIn("gap", self.review().missing[0])

    def test_no_clip_data_differs_from_an_observed_empty_pose(self):
        row = self.events["host"].pop()
        self.assertIn("no clip observations", self.review().missing[0])
        row["clips"] = []
        self.events["host"].append(row)
        self.assertIn("no clip playing", self.review().failures[0])


class ExitCapture(unittest.TestCase):
    """Use the actual trace lifecycle with local replies. Never open a connection or capture a screen."""

    def setUp(self):
        self.folder = Path(self.enter_temp())
        self.ctx = Session()
        self.ctx.held_a_frame = Mock()
        self.ride = mounts.Ride(self.ctx, 42)
        self.ride.last = views("1", True)
        self.bodies, self.events = exit_samples(self.ride.last, dict.fromkeys(checks.PLAYERS, [110, 85, 60]))
        self.stops, self.dropped = [], 0
        for who in checks.PLAYERS:
            self.ctx.game(who).rpc = Mock(side_effect=lambda request, timeout=3, who=who: self.reply(who, request))
        for replacement in (patch("coop_harness.objects.TRACES", self.folder),
                            patch.dict("os.environ", COOP_TRACE_VIDEO="0"),
                            patch.object(AnimTrace, "_logs")):
            replacement.start()
            self.addCleanup(replacement.stop)

    def enter_temp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        return directory.name

    def reply(self, who, request):
        cmd = request["cmd"]
        if request.get("stop"):
            self.stops.append((who, cmd))
            entries = (self.bodies if cmd == "body_trace" else self.events)[who]
            return dict(ok=True, entries=entries, dropped=self.dropped)
        return dict(ok=True, entries=[], dropped=0)

    def test_bank_keeps_the_frames_and_floor_of_a_failed_stop(self):
        self.ride.bank, self.ride.agreed = True, self.ride.last
        self.ctx.terrain_scan = Mock(return_value={"ok": True, "columns": [[[-10]]]})
        with self.assertRaisesRegex(Failure, "stop failed"):
            with self.ride.driving("guest"):
                raise Failure("stop failed")
        path = next(self.folder.rglob("drive.json"))
        self.assertEqual(json.loads(path.read_text())["frames"], self.bodies)
        for who in checks.PLAYERS:
            self.assertTrue((path.parent / f"{who}-terrain.json").exists())
            self.assertIn((who, "body_trace"), self.stops)
        self.assertFalse(self.ctx.OPEN_TRACES)

    def test_bank_requires_the_drawn_horse(self):
        self.ride.bank, self.ride.agreed = True, self.ride.last
        self.bodies, self.events = exit_samples(self.ride.last, dict.fromkeys(checks.PLAYERS, [110] * 25))
        self.ctx.terrain_scan = Mock(return_value={"ok": True})
        with self.assertRaisesRegex(Inconclusive, "horse identity"), mounts.checked(self.ride):
            with self.ride.driving("host"):
                pass  # The stub supplies rider frames instead of the requested horse.
        path = next(self.folder.rglob("findings.json"))
        self.assertTrue(json.loads(path.read_text())["missing"])

    def film_plains(self, paths, error=None, dropped=0):
        """Each screen draws its own player and the other's copy."""
        self.ride.agreed = self.ride.last
        for who, number in checks.PLAYERS.items():
            other = self.ride.last[who]["riders"]["2" if number == "1" else "1"]["form"]
            self.bodies[who] = [dict(t=16000 * i, playback=16 * i, id=form, world=11, subject=form, actor_life=5,
                                     pelvis=[x, 0, 100])
                                for i, x in enumerate(paths[who]) for form in (0x14, other)]
            self.events[who] = [dict(kind="clips", actor=form, t=0, clips=["HorseRun"],
                                     detail={"HorseRun": dict(loaded=True)}) for form in (0x14, other)]
        self.dropped = dropped
        with self.ride.driving("host"):
            self.assertIsNotNone(self.ride.recording)
            if error:
                raise error

    def test_the_plains_drive_judges_every_frame_on_both_screens(self):
        smooth, jump = [0, 10, 20, 30], [0, 10, 110, 120]
        self.film_plains(dict(host=smooth, guest=smooth))
        self.assertEqual((self.ride.failures, self.ride.missing), ([], []))
        self.assertIsNone(self.ride.recording)
        self.film_plains(dict(host=smooth, guest=jump))
        self.assertRegex(" ".join(self.ride.failures), r"W1-host FAIL \[guest")
        self.assertNotIn("[host", " ".join(self.ride.failures))
        self.assertTrue(next(self.folder.rglob("findings.json")).exists())

    def test_a_plains_drive_without_frames_is_unproven(self):
        smooth = [0, 10, 20, 30]
        self.film_plains(dict(host=smooth, guest=smooth), dropped=3)
        self.assertIn("dropped samples", " ".join(self.ride.missing))
        self.ride.missing.clear()
        self.film_plains(dict(host=smooth, guest=[]))
        self.assertIn("fewer than two body samples", " ".join(self.ride.missing))
        self.assertFalse(self.ride.failures)

    def test_a_crash_during_a_plains_drive_still_releases_the_film(self):
        smooth = [0, 10, 20, 30]
        with self.assertRaises(GameCrash):
            self.film_plains(dict(host=smooth, guest=smooth), error=GameCrash("guest crashed"))
        self.assertEqual(len(self.stops), 4)
        self.assertIsNone(self.ride.recording)
        self.assertFalse(self.ctx.OPEN_TRACES)

    def test_timeout_saves_both_games_even_when_cleanup_fails_on_one(self):
        def broken(request, timeout=3):
            if request["cmd"] == "body_trace" and request.get("stop"):
                raise OSError("lost host")
            return self.reply("host", request)

        self.ctx.host.rpc.side_effect = broken
        with self.assertRaisesRegex(Failure, "original timeout"):
            with mounts.watch_ride(self.ride, "M3", "guest") as capture:
                capture.pressed = 20000
                raise Failure("original timeout")
        self.assertIn(("guest", "body_trace"), self.stops)
        self.assertIn(("host", "anim_trace"), self.stops)
        self.assertIn(("guest", "anim_trace"), self.stops)
        self.assertIn("lost host", " ".join(self.ride.missing))
        self.assertTrue(next(self.folder.rglob("exit.json")).exists())
        self.assertFalse(self.ctx.OPEN_TRACES)

    def test_interrupted_start_stops_every_recorder_it_started(self):
        def refused(request, timeout=3):
            if request.get("refs"):
                return dict(ok=False, error="unavailable")
            return self.reply("guest", request)

        self.ctx.guest.rpc.side_effect = refused
        with self.assertRaisesRegex(TestFailure, "unavailable"):
            with mounts.watch_ride(self.ride, "M3", "guest"):
                self.fail("input must not run")
        self.assertIn(("host", "body_trace"), self.stops)
        self.assertIn(("host", "anim_trace"), self.stops)
        self.assertIn(("guest", "anim_trace"), self.stops)
        self.assertFalse(self.ctx.OPEN_TRACES)

    def test_success_records_both_games_and_an_interruption_releases_them(self):
        with mounts.watch_ride(self.ride, "M3", "guest") as capture:
            capture.pressed = 20000
        self.assertFalse(self.ride.failures or self.ride.missing)
        self.assertEqual(len(self.stops), 4)
        saved = json.loads(next(self.folder.rglob("exit.json")).read_text())
        self.assertEqual(saved["frames"], self.bodies)
        with self.assertRaises(KeyboardInterrupt):
            with mounts.watch_ride(self.ride, "M4", "guest"):
                raise KeyboardInterrupt
        self.assertEqual(len(self.stops), 8)
        self.assertIsNone(self.ride.recording)

    def test_a_known_jump_wins_over_missing_video(self):
        with self.assertRaisesRegex(Inconclusive, "lost video"), mounts.checked(self.ride):
            self.ride.missing.append("lost video")
        with self.assertRaisesRegex(TestFailure, "jump.*lost video") as caught, mounts.checked(self.ride):
            self.ride.failures.append("jump")
        self.assertNotIsInstance(caught.exception, Inconclusive)
