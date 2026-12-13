"""The two native views can disagree even with the same apparent pose."""
import math
import unittest
from unittest.mock import Mock, patch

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
                                   graph=seated, controller=seated, installed=seated, readers=0,
                                   third_controllers=int(seated), first_controllers=0)
        result[who] = dict(world=11, player=int(number), horse=horse, riders=riders,
                           mount_camera=passenger or number == driver)
    return result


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
        self.assertFalse(mounts.agree(rows, "1", True, adopted=True))
        original.update(adopted=True, graph=False, controller=False, installed=False)
        self.assertTrue(mounts.agree(rows, "1", True, adopted=True))
        self.assertFalse(mounts.agree(rows, "1", True))
        original["third_controllers"] = 0
        self.assertFalse(mounts.agree(rows, "1", True, adopted=True))
        original["third_controllers"] = 1
        for who, player in (("host", "2"), ("guest", "1"), ("guest", "2")):
            with self.subTest(who=who, player=player):
                with patch.dict(rows[who]["riders"][player], adopted=True, graph=False, installed=False):
                    self.assertFalse(mounts.agree(rows, "1", True, adopted=True))

    def test_no_session_starts_before_the_native_seat_is_ready(self):
        def sample(label, observe, timeout, **kw):
            if result := observe():
                return result
            raise Failure(label)

        ctx = Mock(failure=Failure)
        ctx.wait_for.side_effect = sample
        horse = dict(form=0xff001122, base=mounts.HORSE, handle=101, yaw=0, position=[100, 100, 0],
                     mode="local", model=True, root=[100, 100, 0], dead=False)
        placement = dict(riding=True, ridden=True, getting_on_off=False)
        with patch.object(mounts.population, "fresh"), patch.object(mounts.pickup, "connect") as connect:
            for sit, rider, mount in ((2, False, False), (3, True, False), (3, False, True)):
                with self.subTest(sit=sit, rider=rider, mount=mount):
                    player = dict(state={"sit_sleep": sit}, placement=placement)
                    body = dict(mod={"fade_state": 0}, placement=placement)
                    ctx.player_command.side_effect = [dict(actors=[]), dict(actors=[horse]), dict(actor=body),
                                                      dict(actor=player), dict(actor=body)]
                    ctx.graph_bools.side_effect = [dict(bIsRiding=True, bIsSynced=rider), dict(bIsSynced=mount)]
                    with self.assertRaisesRegex(Failure, "seated"):
                        mounts.mounted_join(ctx)
                    ctx.activate_ref.assert_called_once_with("host", horse["form"], "horse")
                    ctx.activate_ref.reset_mock()
            connect.assert_not_called()

    def test_free_horse_uses_the_flank_clear_of_the_recent_driver(self):
        # 042025, after both seats retired. The old guest spot put the host in the crosshair.
        row = views()["guest"]
        row["horse"].update(yaw=1.025, position=[18273, -46638, -164], form=99)
        row["riders"]["1"]["position"] = [18208, -46564, -178]
        row.update(first_person=True, target=99, ride_prompt=True)
        ctx = Mock()
        ctx.wait_for.side_effect = lambda label, check, timeout, **kw: check()

        def move(who, command):
            if ".setpos" in command:
                _, axis, value = command.split()
                p = row["riders"]["2"]["position"]
                p["xy".index(axis)] = float(value)
                row["eye"] = [p[0], p[1], -60]

        ctx.console_on.side_effect = move
        with patch.object(mounts, "read", return_value=row), patch.object(mounts.carry, "key") as key:
            mounts.mount(ctx, 7, "guest")
        point = row["riders"]["2"]["position"][:2]
        self.assertAlmostEqual(math.dist(point, row["horse"]["position"][:2]), 130, places=2)
        self.assertGreater(math.dist(point, row["riders"]["1"]["position"][:2]), 150)
        key.assert_called_once_with(ctx, "guest", "e", 0.12)

    def test_each_game_uses_its_own_handles(self):
        for driver in ("1", "2"):
            for passenger in (False, True):
                self.assertTrue(mounts.agree(views(driver, passenger), driver, passenger))
        rows = views("1", True)
        rows["guest"]["horse"]["driver"] = rows["host"]["horse"]["driver"]
        self.assertFalse(mounts.agree(rows, "1", True))

    def test_passenger_cannot_take_controls_or_replace_the_driver(self):
        rows = views("1", True)
        rows["guest"]["horse"]["steering"] = True
        self.assertFalse(mounts.agree(rows, "1", True))
        rows = views("1", True)
        rows["host"]["riders"]["1"]["serial"] += 1
        self.assertFalse(mounts.agree(rows, "1", True))

    def test_copy_must_really_follow_with_both_bindings(self):
        for key, value in (("position", [120, 20, 0]), ("root", [120, 20, 0]), ("pose", False), ("graph", False),
                           ("controller", False), ("installed", False), ("target", 0), ("rider", 0)):
            with self.subTest(key=key):
                rows = views("1", True)
                rows["host"]["riders"]["2"][key] = value
                self.assertFalse(mounts.agree(rows, "1", True))

    def test_no_exit_while_a_binding_reader_or_pair_survives(self):
        self.assertTrue(mounts.agree(views()))
        for key in ("interaction", "readers", "controller", "graph", "paired", "pending", "slot"):
            with self.subTest(key=key):
                rows = views()
                rows["guest"]["riders"]["1"][key] = 1
                self.assertFalse(mounts.agree(rows))

    def test_controllers_on_either_root_even_without_a_link(self):
        rows = views("2", True)
        passenger = rows["host"]["riders"]["1"]
        passenger["first_controllers"] = 1
        self.assertTrue(mounts.agree(rows, "2", True))
        passenger["third_controllers"] = 2
        self.assertFalse(mounts.agree(rows, "2", True))
        for root in ("third_controllers", "first_controllers"):
            rows = views()
            rows["host"]["riders"]["1"][root] = 1
            self.assertFalse(mounts.agree(rows))

    def test_replacement_and_different_world(self):
        rows = views()
        before = mounts.identities(rows)
        rows["guest"]["horse"]["handle"] += 20
        self.assertNotEqual(before, mounts.identities(rows))
        rows["host"]["world"] += 1
        self.assertFalse(mounts.agree(rows))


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
        self.assertTrue(mounts.strides(walk()))
        self.assertFalse(mounts.strides(walk(rigid=True)))

    def test_advancing_graph_with_no_visible_hoof_pair_does_not_count(self):
        for feet in ({}, {"HorseLFrontHoof": [1, 0, 0]}):
            self.assertFalse(mounts.strides([dict(s, feet=feet) for s in walk()]))

    def test_graph_progress_and_continuity_are_required(self):
        self.assertFalse(mounts.strides([dict(s, played=550) for s in walk()]))
        for key, value in (("graph", 9), ("handle", 101), ("life", 7), ("root", [400, 0, 0]), ("played", 1)):
            with self.subTest(key=key):
                samples = walk()
                samples[2][key] = value
                self.assertFalse(mounts.strides(samples))
