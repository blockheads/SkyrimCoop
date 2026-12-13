"""The two native views can disagree even with the same apparent pose."""
import ast
import math
import unittest
from pathlib import Path
from unittest.mock import Mock, call, patch

from .checks import mounts as checks
from .errors import TestFailure as Failure
from .registrations import register_flows
from .registry import Registry
from .runner import Runner
from .scenarios import native_mounts as mounts


def views(driver=None, passenger=False):
    result = {}
    for who, number in mounts.PLAYERS.items():
        base = int(number) * 100
        body = dict(life=5, root=[10, 20, 0], position=[10, 20, 0], changing=False, paired=False, dead=False)
        horse = dict(body, handle=base, interaction=bool(driver), driver=base + int(driver) if driver else 0,
                     target=base if driver else 0, steering=number == driver)
        riders = {}
        for player in mounts.PLAYERS.values():
            handle = base + int(player)
            seated = passenger or player == driver
            riders[player] = dict(body, handle=handle, nodes=True, interaction=seated, rider=handle if seated else 0,
                                   target=base if seated else 0, pending=False, sit=3 if seated else 0, pose=seated,
                                   serial=handle + 10 if seated else 0, slot=horse["driver"] + 10 if driver else 0,
                                   adopted=False, graph=seated, controller=seated, installed=seated, readers=0,
                                   third_controllers=int(seated), first_controllers=0)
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
                    self.assertIn(module, {"math", "itertools", "dataclasses", "collections"}, path)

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
        for rows in (solo, both):
            rows["host"]["horse"]["form"] = horse["form"]
            rows["host"]["riders"]["1"].update(adopted=True, installed=False, controller=False, graph=False)
        both["guest"]["horse"]["form"] = 42
        both["guest"]["target"] = solo["host"]["target"] = 0
        free, later = views(), views()
        free["guest"]["horse"].update(graph=8, played=120)
        later["guest"]["horse"].update(graph=8, played=150)
        # Each E press needs a clear local crosshair, followed by observations from both games.
        reads = [*solo.values(), *both.values(), both["guest"], *solo.values(),
                 solo["host"], *free.values(), *later.values()]
        with (patch.object(mounts.population, "fresh"), patch.object(mounts, "connect"),
              patch.object(mounts, "shared_horse", return_value=7), patch.object(mounts, "mount"),
              patch.object(mounts, "drive", return_value=both), patch.object(mounts, "read", side_effect=reads) as read,
              patch.object(mounts, "log"), patch("coop_harness.actions.input.log")):
            mounts.mounted_join(ctx)
        self.assertEqual(ctx.hold_key.call_args_list, [call("guest", "e", 0.12), call("host", "e", 0.12)])
        self.assertEqual(read.call_count, len(reads))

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
            mounts.mount(ctx, 7, "guest")
        ctx.place_before.assert_called_once_with("guest", 99, 130, bearing=bearing)
        self.assertFalse(any(".setpos" in command for (_, command), _ in ctx.console_on.call_args_list))
        key.assert_called_once_with(ctx, "guest", "e", 0.12)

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
        with patch.object(mounts, "read", side_effect=rows.values()) as read:
            with self.assertRaises(Failure) as caught:
                mounts.Ride(ctx, 42).until("exit", checks.release_problems)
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
