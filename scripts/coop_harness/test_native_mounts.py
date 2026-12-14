"""The two native views can disagree even with the same apparent pose."""
import ast
import json
import tempfile
from contextlib import nullcontext
import math
import unittest
from pathlib import Path
from unittest.mock import Mock, call, patch

from .checks import mounts as checks
from .checks.riders import above_saddle, rider_motion, range_excess
from .objects import AnimTrace
from .session import Session
from .errors import Inconclusive, TestFailure as Failure
from .registrations import register_flows
from .registry import Registry
from .runner import Runner
from .scenarios import native_mounts as mounts


def views(driver=None, passenger=False):
    result = {}
    for who, number in mounts.PLAYERS.items():
        base = int(number) * 100
        body = dict(life=5, root=[10, 20, 0], position=[10, 20, 0], changing=False, paired=False, dead=False)
        horse = dict(body, form=base, handle=base, yaw=0, interaction=bool(driver), driver=base + int(driver) if driver else 0,
                     target=base if driver else 0, steering=number == driver)
        riders = {}
        for player in mounts.PLAYERS.values():
            handle = base + int(player)
            seated = passenger or player == driver
            riders[player] = dict(body, form=handle, handle=handle, nodes=True, interaction=seated, rider=handle if seated else 0,
                                   target=base if seated else 0, pending=False, sit=3 if seated else 0, pose=seated,
                                   serial=handle + 10 if seated else 0, slot=horse["driver"] + 10 if driver else 0,
                                   adopted=False, graph=seated, controller=seated, installed=seated, readers=0,
                                   third_controllers=int(seated), first_controllers=0, collides=not seated,
                                   grounded=not seated)
        result[who] = dict(world=11, player=int(number), horse=horse, riders=riders,
                           mount_camera=passenger or number == driver)
    return result


def sample(label, observe, timeout, **kw):
    if result := observe():
        return result
    raise Failure(label)


def solo_start(ctx, sit=3, rider=False, mount=False):
    horse = dict(form=0xff001122, base=mounts.HORSE, handle=100, yaw=0, position=[100, 100, 0],
                 mode="local", model=True, root=[100, 100, 0], dead=False)
    placement = dict(riding=True, ridden=True, getting_on_off=False)
    player = dict(state={"sit_sleep": sit}, placement=placement)
    body = dict(mod={"fade_state": 0}, placement=placement)
    ctx.wait_for.side_effect = sample
    ctx.player_command.side_effect = [dict(actors=[]), dict(actors=[horse]), dict(actor=body),
                                      dict(actor=player), dict(actor=body)]
    ctx.graph_bools.side_effect = [dict(bIsRiding=True, bIsSynced=rider), dict(bIsSynced=mount)]
    return horse


class NativeSeats(unittest.TestCase):
    def test_checks_read_values_without_loading_the_harness(self):
        for path in Path(checks.__file__).parent.glob("*.py"):
            for node in ast.walk(ast.parse(path.read_text(), str(path))):
                if isinstance(node, ast.ImportFrom):
                    self.assertLessEqual(node.level, 1, path)
                    modules = [] if node.level else [node.module]
                elif isinstance(node, ast.Import):
                    modules = [item.name for item in node.names]
                else:
                    continue
                for module in modules:
                    self.assertIn(module, {"math", "statistics", "itertools", "dataclasses", "collections", "bisect"}, path)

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
        with patch.object(mounts.population, "fresh"), patch.object(mounts.pickup, "connect") as connect:
            for sit, rider, mount in ((2, False, False), (3, True, False), (3, False, True)):
                with self.subTest(sit=sit, rider=rider, mount=mount):
                    ctx = Mock(failure=Failure)
                    horse = solo_start(ctx, sit, rider, mount)
                    with self.assertRaisesRegex(Failure, "seated"):
                        mounts.mounted_join(ctx)
                    ctx.activate_ref.assert_called_once_with("host", horse["form"], "horse")
                    ctx.place_before.assert_called_once_with("host", horse["form"], 130, bearing=90)
            connect.assert_not_called()

    def test_mounted_join_dismounts_the_guest_then_the_original_driver(self):
        ctx = Mock(failure=Failure)
        horse = solo_start(ctx)
        solo, both = views("1"), views("1", True)
        for who, row in solo.items():
            row["riders"]["2"].update(combined_radii=57, passes_horse=who == "host")
        for rows in (solo, both):
            rows["host"]["horse"]["form"] = horse["form"]
            rows["host"]["riders"]["1"].update(adopted=True, installed=False, controller=False, graph=False)
        both["guest"]["horse"]["form"] = 42
        both["guest"]["target"] = solo["host"]["target"] = 0
        solo["guest"].update(target=solo["guest"]["horse"]["form"], ride_prompt=True)
        solo["guest"]["eye"] = [-340, 20, 115]
        free, later = views(), views()
        free["guest"]["horse"].update(graph=8, played=120)
        later["guest"]["horse"].update(graph=8, played=150)
        # Each E press needs a clear local crosshair, followed by observations from both games.
        reads = [*solo.values(), *solo.values(), *both.values(), both["guest"], *solo.values(), *solo.values(),
                 solo["guest"], solo["guest"], solo["host"], *free.values(), *free.values(), *later.values()]
        ctx.wait_for.side_effect = lambda label, observe, *a, **kw: observe() or sample(label, observe, *a, **kw)
        with (patch.object(mounts.population, "fresh"), patch.object(mounts, "connect"),
              patch.object(mounts, "shared_horse", return_value=7), patch.object(mounts, "approach"),
              patch.object(mounts, "drive", return_value=both), patch.object(mounts, "read", side_effect=reads) as read,
              patch.object(mounts, "monotonic", side_effect=[0, 0.4, 2, 2.4]),
              patch.object(mounts, "watch_ride", return_value=nullcontext(Mock())) as record,
              patch.object(mounts, "log"), patch("coop_harness.actions.input.log")):
            mounts.mounted_join(ctx)
        self.assertEqual(ctx.hold_key.call_args_list,
                         [call("guest", "e", 0.12), call("guest", "e", 0.12), call("host", "e", 0.12)])
        self.assertEqual(read.call_count, len(reads))
        self.assertEqual([entry.args[1:] for entry in record.call_args_list],
                         [("M2-passenger", "guest"), ("M3-passenger", "guest"), ("M4-driver", "host")])

    def test_an_exit_waits_for_ground_and_stable_capsules(self):
        ctx = Mock(failure=Failure)
        ride = mounts.Ride(ctx, 42)
        standing = views("1")
        guest = standing["guest"]["riders"]["2"]
        copy = standing["host"]["riders"]["2"]

        def check(label, observe, timeout, **kwargs):
            guest["grounded"] = False
            self.assertIsNone(observe())
            guest["grounded"] = True
            self.assertIsNone(observe())
            copy["collides"] = False
            self.assertIsNone(observe())
            copy["collides"] = True
            self.assertIsNone(observe())
            self.assertIsNone(observe())
            return observe()

        ctx.wait_for.side_effect = check
        with (patch.object(mounts, "read", side_effect=lambda _ctx, who, _: standing[who]),
              patch.object(mounts, "monotonic", side_effect=[0, 0.5, 0.7, 0.9])):
            self.assertEqual(ride.landed("guest gets off", ("guest",), lambda r: checks.seat_problems(r, "1")),
                             standing)

    def test_watcher_looks_at_saddle_height_from_the_climbing_side(self):
        ctx = Mock(failure=Failure)
        ctx.wait_for.side_effect = sample
        ride = mounts.Ride(ctx, 7)
        ride.last = views()
        guest = ride.last["guest"]
        guest["eye"] = [-340, 20, 115]
        with patch.object(mounts, "read", return_value=guest):
            mounts.watch_from_flank(ride, "guest")
        ctx.place_before.assert_called_once_with("guest", guest["horse"]["form"], 350, bearing=270)
        ctx.held_a_frame.assert_called_once_with("guest")
        self.assertEqual(ctx.console_on.call_args_list,
                         [call("guest", "player.setangle z 90.000"), call("guest", "player.setangle x -2.454")])
        ctx.hold_key.assert_not_called()

    def test_guest_looks_back_at_the_landed_host_without_repositioning_either_player(self):
        ctx = Mock(failure=Failure)
        ride = Mock(ctx=ctx)
        riding = views("2", True)
        free = views()
        for rows in (riding, free):
            rows["guest"]["horse"].update(graph=10, played=100)
        guest = free["guest"]
        guest["eye"] = [-125, 20, 205]
        guest["riders"]["1"]["position"] = [10, 20, 0]
        guest["riders"]["2"]["position"] = [10, 132, 0]

        def landing(label, departing, check):
            self.assertTrue(check(riding))
            driver = guest["riders"]["2"]
            for field, value in (("paired", True), ("grounded", False), ("changing", True), ("sit", 4),
                                 ("interaction", True)):
                with patch.dict(driver, {field: value}):
                    self.assertTrue(check(free))
            with patch.dict(guest, mount_camera=True):
                self.assertTrue(check(free))
            ctx.console_on.assert_not_called()
            # M7 in 055344. The returning camera is still behind the horse. Turn from the driver's feet.
            with patch.dict(guest["riders"]["1"], sit=3):
                self.assertTrue(check(free))
                self.assertTrue(check(free))
            ctx.console_on.assert_called_once_with("guest", "player.setangle z 180.000")
            return free

        ride.landed.side_effect = landing
        with (patch.object(mounts, "watch_ride"), patch.object(mounts, "ready_to_exit"),
              patch.object(mounts, "key", return_value=1000) as press,
              patch.object(mounts, "contact_problems", return_value=[])):
            mounts.driver_gets_off(ride, "guest", riding)
        press.assert_called_once_with(ctx, "guest", "e", 0.12)
        ctx.place_before.assert_not_called()
        self.assertEqual(ctx.console_on.call_args_list,
                         [call("guest", "player.setangle z 180.000"), call("guest", "player.setangle z 90.000"),
                          call("guest", "player.setangle x 45.000")])

    def test_driver_swap_keeps_the_same_climbing_side_in_view(self):
        ctx = Mock(failure=Failure)
        ride = mounts.Ride(ctx, 7)
        ride.last = views("1")
        with patch.object(mounts, "aim_at_horse"):
            mounts.watch_from_flank(ride, "guest", swap=True)
            ride.last = views()
            mounts.watch_from_flank(ride, "host", swap=True)
            ride.bank = True
            mounts.watch_from_flank(ride, "host", swap=True)
        for name in checks.PLAYERS:
            ctx.place_before.assert_any_call(name, ride.last[name]["horse"]["form"], 350, bearing=245)
        ctx.place_before.assert_called_with("host", ride.last["host"]["horse"]["form"], 350, bearing=270)

    def test_wait_for_the_watchers_eye_to_settle_after_leaving_horse_camera(self):
        ctx = Mock(failure=Failure)

        def check(label, observe, timeout):
            self.assertIsNone(observe())
            self.assertIsNone(observe())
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

    def test_bank_runs_both_drives_without_asking_for_an_exit_from_a_bobbing_stop(self):
        ctx = Mock(failure=Failure)
        with (patch.object(mounts, "spawn", return_value=7) as spawn,
              patch.object(mounts, "both_drives") as drives, patch.object(mounts, "driver_gets_off") as exit):
            mounts.bank(ctx)
        spawn.assert_called_once_with(ctx, 58.73)
        self.assertTrue(drives.call_args.args[0].bank)
        exit.assert_not_called()

    def test_horizontal_stop_keeps_the_distance_limits_on_the_bank(self):
        rows = views("1", True)
        rows["guest"]["horse"]["position"] = [10, 20, 18]
        self.assertTrue(checks.seat_problems(rows, "1", True))
        self.assertFalse(checks.seat_problems(rows, "1", True, horizontal=True))
        rows["guest"]["horse"]["position"][0] += 12
        self.assertTrue(checks.seat_problems(rows, "1", True, horizontal=True))

    def test_measured_jump_survives_a_later_harness_error(self):
        ctx = Mock(failure=Failure)
        def interrupted(ride, who):
            ride.failures.append("M1 jump")
            raise OSError("trace lost")
        with (patch.object(mounts, "spawn", return_value=1), patch.object(mounts.Ride, "until"),
              patch.object(mounts, "board_driver", side_effect=interrupted),
              self.assertRaisesRegex(Failure, "M1 jump.*trace lost") as caught):
            mounts.run(ctx)
        self.assertNotIsInstance(caught.exception, Inconclusive)
        self.assertIsInstance(caught.exception.__cause__, OSError)

    def test_free_horse_uses_the_flank_clear_of_the_recent_driver(self):
        # 042025, after both seats retired. The old guest spot put the host in the crosshair.
        row = views()["guest"]
        row["horse"].update(yaw=1.025, position=[18273, -46638, -164], form=99)
        row["riders"]["1"]["position"] = [18208, -46564, -178]
        row.update(first_person=True, target=99, ride_prompt=True)
        ctx = Mock()
        ctx.wait_for.side_effect = sample
        # The checked placement can choose the next clear bearing, 20 degrees from the requested one.
        bearing = math.degrees(row["horse"]["yaw"]) + 90
        angle = math.radians(bearing + 20)
        x, y, z = row["horse"]["position"]
        point = [x + 130 * math.sin(angle), y + 130 * math.cos(angle)]
        row["riders"]["2"]["position"] = [*point, z]
        row["eye"] = [*point, -60]
        with patch.object(mounts, "read", return_value=row), patch.object(mounts, "key") as key:
            mounts.approach(ctx, 7, "guest")
        ctx.place_before.assert_called_once_with("guest", 99, 130, bearing=bearing)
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

    def test_only_the_copy_can_overlap_the_horse_on_landing_in_either_direction(self):
        for passenger, number in checks.PLAYERS.items():
            rows = views()
            for who, row in rows.items():
                row["riders"][number].update(combined_radii=57, passes_horse=who != passenger)
            self.assertFalse(checks.contact_problems(rows, passenger))
            copy = rows["guest" if passenger == "host" else "host"]["riders"][number]
            copy["passes_horse"] = False
            self.assertIn("expected True", " ".join(checks.contact_problems(rows, passenger)))
            copy["position"] = [10, 80, 0]
            self.assertFalse(checks.contact_problems(rows, passenger))
            rows[passenger]["riders"][number]["passes_horse"] = True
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

    def test_after_both_land_the_host_steps_back_and_the_guest_can_see_the_host_clear(self):
        ctx = Mock(failure=Failure)
        ride = mounts.Ride(ctx, 7)
        ride.last, clear = views(), views()
        for rows, tick in ((ride.last, 10), (clear, 11)):
            rows["guest"]["horse"].update(graph=1, played=tick)
            rows["guest"]["eye"] = [100, 20, 70]
        for row in clear.values():
            row["riders"]["1"].update(combined_radii=50, position=[-100, 20, 0], root=[-100, 20, 0], passes_horse=False)
        self.assertFalse(checks.walk_clear_problems(ride.last, clear, "host"))
        clear["guest"]["riders"]["1"]["passes_horse"] = True
        self.assertIn("passes_horse=True", " ".join(checks.walk_clear_problems(ride.last, clear, "host")))
        clear["guest"]["riders"]["1"]["passes_horse"] = False
        for row in clear.values():
            row["horse"].update(position=[16, 28, 0], root=[16, 28, 0])
        later = dict(clear, guest=dict(clear["guest"], horse=dict(clear["guest"]["horse"], played=12)))
        ctx.wait_for.side_effect = lambda label, observe, *a, **kw: observe() or sample(label, observe, *a, **kw)
        with (patch.object(mounts, "spawn", return_value=7), patch.object(mounts, "both_drives"),
              patch.object(mounts, "driver_gets_off"), patch.object(mounts, "Ride", return_value=ride),
              patch.object(mounts, "read", side_effect=[*clear.values(), *later.values(), *later.values()]),
              patch.object(mounts, "monotonic", side_effect=[0, 0.4]), patch.object(mounts, "log") as log,
              patch.object(mounts, "key") as press):
            mounts.run(ctx)
        press.assert_called_once_with(ctx, "host", "s", 1.5)
        for who in mounts.PLAYERS:
            log.assert_any_call(f"[{who}] horse moved 10.0 units in 3D as the host walked clear")
        ctx.place_before.assert_not_called()
        self.assertEqual(ctx.console_on.call_args_list[0], call("guest", "player.setangle z 270.000"))

    def test_guest_driver_exit_reports_both_failures_from_the_last_sample(self):
        # Riverwood 20261213-160728. Both riders on foot, no guest graph record.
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

        def timeout(label, observe, seconds, *, explain):
            self.assertIsNone(observe())
            raise Failure(explain())

        ctx = Mock()
        ctx.wait_for.side_effect = timeout
        with tempfile.TemporaryDirectory() as folder, patch.object(mounts, "read", side_effect=rows.values()) as read:
            ctx.new_run_dir.return_value = Path(folder)
            with self.assertRaises(Failure) as caught:
                mounts.Ride(ctx, 42).until("exit", checks.release_problems)
            self.assertEqual(json.loads((Path(folder) / "last.json").read_text()), rows)
        self.assertEqual(str(caught.exception), f"{paired} | {playback}")
        self.assertEqual(read.call_count, 2)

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
                                controller={"filter": 30})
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
        # M7, 20261214-030655. For one frame the horse, instead of the copy, had collision off.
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
        with patch.dict(self.bodies["host"][1], position_3d=[50, 0, 0]):
            self.assertIn("[host] guest pelvis step", " ".join(board().failures))
        with patch.dict(self.bodies["host"][1], pelvis=[0, 0, 143]):
            self.assertIn("height +71", " ".join(board().failures))
        self.bodies["host"][4].update(pelvis=[193, 0, 72], position_3d=[193, 0, 0])
        self.assertEqual(len(board().failures), 2)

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
        self.stops = []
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
            return dict(ok=True, entries=entries, dropped=0)
        return dict(ok=True, entries=[], dropped=0)

    def test_drive_records_controller_frames_and_floor_on_a_failed_stop_only_during_review(self):
        self.ctx.terrain_scan = Mock(return_value={"ok": True, "columns": [[[-10]]]})
        with mounts.watch_drive(self.ride, "host"):
            pass
        self.assertFalse(self.stops)
        self.ctx.review_dir = self.folder
        with self.assertRaisesRegex(Failure, "stop failed"):
            with mounts.watch_drive(self.ride, "guest"):
                raise Failure("stop failed")
        path = next(self.folder.rglob("drive.json"))
        self.assertEqual(json.loads(path.read_text())["frames"], self.bodies)
        for who in checks.PLAYERS:
            self.assertTrue((path.parent / f"{who}-terrain.json").exists())
            self.assertIn((who, "body_trace"), self.stops)
        self.assertFalse(self.ctx.OPEN_TRACES)

    def test_bank_requires_the_drawn_horse_in_both_modes(self):
        self.ride.bank = True
        self.bodies, self.events = exit_samples(self.ride.last, dict.fromkeys(checks.PLAYERS, [110] * 25))
        self.ctx.terrain_scan = Mock(return_value={"ok": True})
        with mounts.watch_drive(self.ride, "host"):
            pass  # The stub supplies rider frames instead of the requested horse.
        with self.assertRaisesRegex(Inconclusive, "horse identity"):
            self.ride.check_transitions()
        path = next(self.folder.rglob("findings.json"))
        self.assertTrue(json.loads(path.read_text())["missing"])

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
        with self.assertRaisesRegex(Failure, "unavailable"):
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
        self.ride.missing.append("lost video")
        with self.assertRaisesRegex(Inconclusive, "lost video"):
            self.ride.check_transitions()
        self.ride.failures.append("jump")
        with self.assertRaisesRegex(Failure, "jump.*lost video") as caught:
            self.ride.check_transitions()
        self.assertNotIsInstance(caught.exception, Inconclusive)
