"""Replay both horse tracks without needing either game."""
import unittest

from .checks.terrain import bank_motion
from unittest.mock import Mock


LATE = 180_000  # microseconds a copy shows its driver late: 160 to 220 ms in sixteen recorded rides


def track(form, heights, late=0):
    return [dict(t=20_000 * i + late, position=[0, 0, z], position_3d=[0, 0, z], flags_3d=0, id=form,
                 world=1, actor_life=7, subject=42, registration=18 if form == 202 else None)
            for i, z in enumerate(heights)]


def bank(host, guest, driver="host"):
    before = {who: dict(world=1, horse=dict(form=form, life=7)) for who, form in (("host", 101), ("guest", 202))}
    return bank_motion(driver, 42, before, {"host": host, "guest": guest})


class BankMotion(unittest.TestCase):
    def test_only_the_extra_climbs_fail_even_when_the_horse_finishes_in_place(self):
        # The owner climbs once. The copy jumps, drops, then climbs again.
        host = track(101, [0, 0, 0, 134.5] + [134.5] * 25)
        guest = track(202, [0, 106.7, 0.7, 0.7, 112.2, 134.5] + [134.5] * 23, LATE)
        report = bank(host, guest)
        self.assertFalse(report.missing)
        self.assertEqual(len(report.failures), 2)
        self.assertIn("-106.0", report.failures[0])
        self.assertIn("+111.5", report.failures[1])
        for row in guest[1:4]:
            row["position_3d"][2] = 0
        self.assertFalse(bank(host, guest).failures)

    def test_a_single_climb_can_span_two_frames_without_a_reversal(self):
        host = track(101, [0, 0, 135] + [135] * 20)
        self.assertFalse(bank(host, track(202, [0, 70, 135] + [135] * 20, LATE)).failures)

    def test_a_second_climb_can_begin_before_the_copy_is_all_the_way_down(self):
        # W1 in native-mounts-bank 20261222-120106: the driver climbed twice. Its second climb cut the copy's descent.
        host = track(101, [0, 123.2, 85, 45, 5, 0, 131.4] + [131.4] * 20)
        self.assertFalse(bank(host, track(202, [0, 123.2, 85, 45, 131.4] + [131.4] * 22, LATE)).failures)
        # A climb the driver never made still fails, and so does one that ends elsewhere.
        extra = bank(host, track(202, [0, 123.2, 85, 45, 131.4, 45, 131.4] + [131.4] * 20, LATE)).failures
        self.assertEqual([line for line in extra if "extra" in line],
                         ["[guest] extra horse height step -86.4 at +0.100s", "[guest] extra horse height step +86.4 at +0.120s"])
        self.assertIn("extra", " ".join(bank(host, track(202, [0, 123.2, 85, 45, 195] + [195] * 22, LATE)).failures))

    def test_a_copy_cannot_climb_before_its_driver(self):
        host = track(101, [0] * 15 + [135] * 20)
        self.assertFalse(bank(host, track(202, [0] * 15 + [135] * 20, LATE)).failures)
        self.assertIn("extra horse height step +135.0", " ".join(bank(host, track(202, [0] * 12 + [135] * 23)).failures))

    def test_the_window_begins_between_two_driver_frames_on_a_slope(self):
        # At 510 ms the window starts at 10 ms, halfway down the first 20-unit step.
        host = track(101, [0] + [-20] * 24)
        guest = track(202, [0, -2] + [-20] * 23, 490_000)
        report = bank(host, guest)
        self.assertFalse(report.missing)
        self.assertFalse(report.failures)
        self.assertIn("8.0 outside", " ".join(report.notes))
        # The sample just before the boundary cannot excuse the full 20-unit difference.
        guest[1]["position"][2] = 0
        self.assertIn("10.0 outside", " ".join(bank(host, guest).notes))

    def test_a_jump_has_no_intermediate_height_at_the_window_boundary(self):
        host = track(101, [0] + [-100] * 24)
        guest = track(202, [0, -50] + [-100] * 23, 490_000)
        self.assertIn("50.0 outside", " ".join(bank(host, guest).failures))

    def test_a_slow_float_after_the_rock_cannot_hide_behind_a_perfect_stop(self):
        host = track(101, [0] * 70)
        guest = track(202, list(range(0, 57, 3)) + list(range(57, 0, -3)) + [0] * 32)
        self.assertIn("57.0 outside", " ".join(bank(host, guest).failures))

    def test_a_bobbing_driver_can_match_the_copy_but_cannot_excuse_drift(self):
        guest = track(202, [-256, -235] * 14)
        host = track(101, [-236, -255] * 14, LATE)
        report = bank(host, guest, "guest")
        self.assertFalse(report.failures)
        self.assertFalse(report.missing)
        host[-1]["position_3d"][2] = -190
        report = bank(host, guest, "guest")
        self.assertIn("45.0 outside", " ".join(report.failures))
        self.assertFalse(report.missing)

    def test_unseen_or_replaced_horse_cannot_pass(self):
        for field, value in (("registration", 19), ("id", 101), ("subject", 1), ("world", 2),
                             ("flags_3d", 1 << 20), ("t", 500_000), ("position_3d", None)):
            with self.subTest(field=field):
                guest = track(202, [0] * 24)
                guest[2][field] = value
                self.assertTrue(bank(track(101, [0] * 24), guest).missing)

    def test_the_copy_track_may_start_one_frame_before_its_driver(self):
        # The host's copy began 33 ms before the guest's own track.
        guest = track(202, [0] * 25)
        host = track(101, [0] * 25, -33_000)
        self.assertFalse(bank(host, guest, "guest").missing)
        host[0]["position_3d"][2] = 45
        self.assertIn("45.0 outside", " ".join(bank(host, guest, "guest").failures))
        self.assertTrue(bank(track(101, [0] * 25, -140_000), guest, "guest").missing)
        self.assertTrue(bank(track(101, [0] * 55), guest, "guest").missing)
        self.assertTrue(bank(track(101, [0] * 25), guest[:6] + guest[12:], "guest").missing)

    def test_tracks_must_share_the_stop_window(self):
        guest = track(202, [0] * 25)
        host = track(101, [0] * 25)
        self.assertFalse(bank(host, guest).missing)
        self.assertTrue(bank(host, guest[-10:]).missing)
        for row in guest:
            row["t"] += 520_000
        self.assertTrue(bank(host, guest).missing)


class Terrain(unittest.TestCase):
    """coop_harness/terrain.py: walking from the player's cell over a scan's columns, and the views."""

    def scan(self, floors, player=(0, 0), toward=None, low=()):
        """A scan of one row per string: a digit is a floor that many tens of units up, '#' a block 500 up, ' ' nothing
        hit; 50-unit cells, the west edge at 0. `low`: cells with 60 units of headroom."""
        rows, cols = len(floors), len(floors[0])
        columns = []
        for r, line in enumerate(floors):
            for c, mark in enumerate(line):
                if mark == " ":
                    columns.append([])
                elif mark == "#":
                    columns.append([[500, 1.0, 0, 30, -1, False]])
                else:
                    headroom = 60 if (r, c) in low else -1
                    columns.append([[int(mark) * 10, 1.0, 0, 30, headroom, False]])
        def at(cell, z):
            return [cell[1] * 50 + 25, (rows - cell[0]) * 50 - 25, z]
        return {"cell": 50.0, "rows": rows, "cols": cols, "west": 0.0, "north": rows * 50.0, "columns": columns,
                "capsule": {"max_slope": 45.0, "actor_height": 120.0}, "player": at(player, 0),
                "toward": {"at": at(toward, 0)} if toward else None, "navmesh": {}, "obstacles": []}

    def test_a_player_walks_a_floor_and_a_ramp_but_not_up_a_wall_or_under_a_low_roof(self):
        from coop_harness import terrain
        scan = self.scan(["0000#", "0246#", "0   0", "00000"], low={(3, 4)})
        reached, blocked = terrain.walk(scan)
        self.assertIn((1, 3), reached)            # 0 -> 20 -> 40 -> 60: each rise within 50 tan 45 + 10
        self.assertEqual(blocked[(0, 4)], "wall")
        self.assertEqual(blocked[(3, 4)], "low")
        self.assertEqual(blocked[(2, 1)], "nothing")
        self.assertEqual(terrain.top_view(scan), ["@...#", ".//.#", ".???,", "....^"])  # , cut off by the low roof

    def test_the_walk_starts_on_the_floor_under_the_player_not_a_canopy_over_it(self):
        from coop_harness import terrain
        scan = self.scan(["00"], low={(0, 0)})  # the player's floor reads low: something stands over it
        scan["columns"][0].insert(0, [225, 0.96, 0, 13, -1])  # a tree's flat branches
        reached, _ = terrain.walk(scan)
        self.assertEqual(reached, {(0, 0): 0, (0, 1): 0})

    def test_the_floor_under_a_kettle_is_no_place_to_stand(self):
        from coop_harness import terrain
        scan = self.scan(["00000"] * 5)
        scan["cell"], scan["capsule"]["radius"] = 20.0, 18.0
        scan["west"], scan["north"], scan["player"] = 0.0, 100.0, [10, 90, 0]
        # The inn's columns: a ray drops into the open kettle and meets its bottom, then the floor.
        # The floor's headroom ray starts at the bottom's height and misses it (-1).
        scan["columns"][2 * 5 + 3] = [[5, 1.0, 0x60209, 4, -1, True], [0, 1.0, 0x600A1, 1, -1, False]]
        self.assertEqual(terrain.standable(scan, 2, 3, 120.0), [5])
        self.assertEqual(terrain.standable(scan, 2, 3, 0), [5, 0])  # where a player already stands
        spots = terrain.open_floors(scan)
        for cell in ((2, 3), (2, 2), (1, 3), (1, 2)):  # in it, and where the capsule would reach it
            self.assertNotIn(cell, spots)
        for cell in ((2, 1), (0, 0), (0, 3)):
            self.assertIn(cell, spots)
        scan["columns"][2 * 5 + 3][0][5] = False  # a doorstep of that height is ground
        self.assertIn((2, 2), terrain.open_floors(scan))

    def test_the_way_to_the_navmesh_goes_round_the_wall_of_a_nook(self):
        from coop_harness import terrain
        scan = self.scan(["000", "#00", "0#0"], player=(2, 0))  # the player's nook: a wall north, a wall east
        scan["columns"][2 * 3 + 0] = [[0, 1.0, 0, 30, -1]]
        scan["columns"][2 * 3 + 1] = [[500, 1.0, 0, 30, -1]]
        scan["columns"][1 * 3 + 0] = [[500, 1.0, 0, 30, -1]]
        self.assertIsNone(terrain.route_to_navmesh(scan))  # walled in: no way out
        scan = self.scan(["000", "000", "0#0"], player=(2, 0))
        scan["columns"][2 * 3 + 1] = [[500, 1.0, 0, 30, -1]]
        scan["navmesh"] = {"piece": [0, 0, 0, -1, 0, 0, -1, -1, -1], "z": [0, 0, 0, None, 0, 0, None, None, None]}
        route = terrain.route_to_navmesh(scan, inside=0)
        self.assertEqual([terrain.cell_of(scan, at) for at in route], [(2, 0), (1, 0), (1, 1)])  # up, round the wall, onto it

    def test_a_refused_walk_the_search_paths_runs_its_path_s_start_by_input(self):
        from coop_harness.actions.play_verbs import PlayerVerbs, path_start
        path = [[0, 0, 0], [60, 0, 0], [120, 0, 0], [240, 0, 0], [900, 0, 0]]
        self.assertEqual(path_start({"built": True, "path": path}), {"route": [[60, 0, 0], [120, 0, 0]], "to": [240, 0, 0], "gap": 0.0})
        self.assertIsNone(path_start({"built": False, "path": path}))
        ctx = Mock()
        ctx.resolve.return_value = 0xB6FE4
        ctx.my_position.side_effect = lambda instance: [3300.0, 0.0, 0.0] if ctx.cross.called and ctx.path_leg.call_count > 1 else [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [3339.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.side_effect = lambda *a: "arrived" if ctx.cross.called else "refused"  # refused by the door
        ctx.path_probe.return_value = {"built": True, "path": path, "path_length": 3400}
        self.assertTrue(PlayerVerbs.walk_to(ctx, "", "enemy_1", 100.0, straight=False)["pathed"])
        ctx.cross.assert_called_once()

    def test_with_no_search_path_the_triangles_way_gives_the_first_stretch(self):
        from coop_harness.actions.play_verbs import path_start
        way = [[0, 0, 0], [100, 0, 0], [250, 0, 0], [900, 0, 0]]
        self.assertEqual(path_start({"built": False, "linked": True, "way": way})["to"], [250, 0, 0])
        self.assertIsNone(path_start({"built": False, "linked": False, "way": way}))

    def test_a_way_onto_the_navmesh_runs_corner_to_corner(self):
        from coop_harness.actions.play_verbs import turning_points
        route = [[0, 0, 0], [0, 20, 0], [0, 40, 0], [20, 40, 0], [40, 40, 0], [40, 60, 0]]
        self.assertEqual(turning_points(route), [[0, 40, 0], [40, 40, 0], [40, 60, 0]])

    def test_a_walk_off_the_navmesh_steps_onto_it_before_pathing(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0xB6CE1
        ctx.my_position.side_effect = lambda instance: [950.0, 0.0, 0.0] if ctx.path_leg.called else [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "arrived"
        nook = {"resolved": True, "at": [0, 0, 0], "point": [59, 0, 0]}
        ctx.path_probe.side_effect = lambda *a: {"built": True} if ctx.step_onto_navmesh.called else {"built": False, "start": nook}
        ctx.step_onto_navmesh.return_value = True
        self.assertTrue(PlayerVerbs.walk_to(ctx, "", "enemy_1", 100.0, straight=False)["pathed"])
        ctx.step_onto_navmesh.assert_called_once_with("")

    def test_a_drop_is_not_walked_down(self):
        from coop_harness import terrain
        scan = self.scan(["99", "90"], player=(0, 0))
        reached, blocked = terrain.walk(scan)
        self.assertNotIn((1, 1), reached)
        self.assertEqual(blocked[(1, 1)], "drop")

    def test_the_summary_says_how_far_short_of_the_target_the_walk_ends(self):
        from coop_harness import terrain
        scan = self.scan(["00#00"], toward=(0, 4))
        self.assertIn("the target is not: the nearest walkable cell is 150 units from it", terrain.summary(scan))
        scan = self.scan(["00000"], toward=(0, 4))
        self.assertIn("the target is walkable from here", terrain.summary(scan))

    def test_a_target_on_a_floor_stacked_over_the_walked_one_is_not_walkable(self):
        from coop_harness import terrain
        scan = self.scan(["00"], toward=(0, 1))
        scan["columns"][1].insert(0, [500, 1.0, 0, 30, -1])  # a ledge 500 up over the floor walked
        scan["toward"]["at"][2] = 500
        self.assertIn("the target is not", terrain.summary(scan))

    def test_the_side_view_draws_the_floor_from_the_player_to_the_target(self):
        from coop_harness import terrain
        rows = terrain.side_view(self.scan(["00#00"], toward=(0, 4)))
        self.assertEqual(rows[1], "z    500   x  ")  # the block's top, not walkable
        self.assertEqual(rows[-2], "z      0 @= xT")  # walked, then floor past the block not reached
