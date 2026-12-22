"""Getting-up skeletons follow their owner even when Skyrim blends away from physics."""
import unittest

from coop_harness import Session
from coop_harness.objects import FlightTrace, RagdollTrace
from coop_harness.errors import TestFailure


def trace(copy_bones, copy_bodies, owner_bones=None, hidden=()):
    result = RagdollTrace(Session(), "fixture", {"": {1: "owner"}, "client": {2: "copy"}})
    result.folder = type("Folder", (), {"name": "fixture"})()
    for game, actor, shift, bones, bodies in (("", 1, 0, owner_bones or [50] * 5, [0] * 5),
                                              ("client", 2, 300_000, copy_bones, copy_bodies)):
        result.samples[game] = [{"t": 1_000_000 + shift + i * 16_000, "id": actor, "knock": 6,
                                "head": [bone, 0, 30], "pelvis": [bone, 0, 0],
                                "flags_3d": (1 << 20) if game == "client" and i in hidden else 0,
                                "bodies": [{"bone": [bone, 0, 0], "position": [body, 0, 0],
                                            "motion": 2, "awake": False}]}
                               for i, (bone, body) in enumerate(zip(bones, bodies))]
    return result


class GetUpSkeleton(unittest.TestCase):
    def test_native_physics_offset_does_not_hide_matching_visible_bones(self):
        trace([50] * 5, [15] * 5).check_copy_skeleton("", 1, "client", 2)

    def test_bones_on_their_own_physics_still_must_follow_the_owner(self):
        with self.assertRaises(TestFailure):
            trace([90] * 5, [90] * 5).check_copy_skeleton("", 1, "client", 2)

    def test_copy_only_flickers_still_fail(self):
        with self.assertRaises(TestFailure):
            trace([50, 60, 50, 50, 50], [50, 60, 50, 50, 50]).check_copy_skeleton("", 1, "client", 2)

    def test_flickers_its_owner_has_too_are_skyrims(self):
        # knockdown-front-and-back, 2026-11-11: the host's own Lydia flickers 8 to 55 times a run, her copy as often.
        flicker = [50, 60, 50, 50, 50]
        trace(flicker, flicker, owner_bones=flicker).check_copy_skeleton("", 1, "client", 2)

    def test_a_delay_anywhere_in_its_range_follows_the_owner(self):
        # The copy went down sooner once knocked by its owner's action: 160 ms behind, not the old fixed 300.
        result = trace([50] * 5, [50] * 5)
        for frame in result.samples["client"]:
            frame["t"] -= 140_000
        result.check_copy_skeleton("", 1, "client", 2)

    def test_bones_nobody_sees_are_not_compared(self):
        # Pushed out of the guest's view, Skyrim leaves the culled skeleton where it was.
        trace([50, 50, 90, 90, 50], [50, 50, 90, 90, 50], hidden=(2, 3)).check_copy_skeleton("", 1, "client", 2)


def snapping(owner_at, copy_at, owner_jump=20, copy_jump=20):
    """Both stand still; each one's bone jumps that far for one frame at those frames."""
    result = RagdollTrace(Session(), "fixture", {"": {1: "owner"}, "client": {2: "copy"}})
    for game, actor, shift, at, jump in (("", 1, 0, owner_at, owner_jump), ("client", 2, 200_000, copy_at, copy_jump)):
        result.samples[game] = [{"t": 1_000_000 + shift + i * 16_000, "id": actor, "knock": 6, "position": [0, 0, 0],
                                "head": [0, 0, 30], "pelvis": [0, 0, 0],
                                "bodies": [{"bone": [jump if i in at else 0, 0, 0], "position": [0, 0, 0], "motion": 2,
                                            "awake": True}]} for i in range(80)]
    return result


def falling(bones, bodies, owner_bones=None, motion=2, owner_hidden=False):
    """A copy's fall beside its owner's: where each drawn bone and its body are, frame by frame."""
    result = trace(bones, bodies, owner_bones or [0] * len(bones))
    for game, own in (("", owner_bones or [0] * len(bones)), ("client", bodies)):
        result.samples[game] = [dict(result.samples["client"][0], id=1 if game == "" else 2, t=1_000_000 + i * 16_000,
                                     head=[bone, 0, 30], pelvis=[bone, 0, 0],
                                     flags_3d=(1 << 20) if game == "" and owner_hidden else 0,
                                     bodies=[{"bone": [bone, 0, 0], "position": [body, 0, 0], "motion": motion, "awake": True}])
                                for i, (bone, body) in enumerate(zip(own if game == "" else bones, own))]
    return result.beyond_owner("", 1, "client", 2)


class FallAsDrawn(unittest.TestCase):
    """ragdoll-lies-as-host, 2026-12-18."""

    def test_bodies_that_drift_for_a_frame_under_a_still_skeleton_are_not_seen(self):
        self.assertIsNone(falling([0] * 20, [0] * 5 + [21] + [0] * 14, motion=4))
        self.assertIsNone(falling([0] * 20, [0] * 5 + [40] * 4 + [0] * 11))

    def test_a_drawn_flicker_still_fails(self):
        self.assertRegex(falling([0] * 5 + [12] + [0] * 14, [0] * 20), "flickers")

    def test_a_skeleton_that_jumps_to_its_body_still_fails(self):
        # The bandit's copy: its bodies flew on for a frame or two, then the skeleton jumped 86 to 184 units after them.
        bodies = [0] * 5 + [95] * 15
        self.assertRegex(falling([0] * 6 + [95] * 14, bodies), "jumped 95 units")

    def test_a_throw_as_fast_as_its_owners_is_no_jump(self):
        path = [0] * 5 + [40 * i for i in range(15)]
        self.assertIsNone(falling(path, path, owner_bones=path))

    def test_a_copy_that_speeds_up_to_catch_up_is_no_jump(self):
        # guest-kills-bandit, 2026-12-20: the copy waited 0.12 s for its owner's body, then flew after it.
        path = [0] * 5
        for step in (5, 14, 18, 27, 34, 39, 29, 20, 13, 10, 7, 0, 0, 0, 0):
            path.append(path[-1] + step)
        owner = [min(i * 20, path[-1]) for i in range(len(path))]
        self.assertIsNone(falling(path, path, owner_bones=owner))

    def test_one_foot_springing_to_its_owners_pose_is_not_the_body_jumping(self):
        # ragdoll-lies-as-host-hillside, 2026-12-20: a foot 35 units from its owner's at the death, the rest within 11.
        result = trace([0] * 20, [0] * 20, [0] * 20)
        def jumps(moved, far=35):
            frames = [dict(result.samples["client"][0], t=1_000_000 + i * 16_000, flags_3d=0, head=[0, 0, 30], pelvis=[0, 0, 0],
                           bodies=[{"bone": [far if i > 9 and bone < moved else 0, 0, 0], "position": [0, 0, 0], "motion": 2,
                                    "awake": True} for bone in range(18)]) for i in range(20)]
            return result.drawn_jump(frames, 25)
        self.assertEqual(jumps(1), 0)
        self.assertEqual(jumps(3), 35)
        # One limb flung across the room is plain to see.
        self.assertEqual(jumps(1, 50), 0)
        self.assertEqual(jumps(1, 51), 51)

    def test_the_first_frame_of_a_jump_that_goes_on_still_fails(self):
        # Lydia's copy put back where her fall began, 2026-12-20: 75 units, then 57, from lying still.
        path = [0] * 5 + [75, 132, 60] + [0] * 12
        self.assertRegex(falling(path, path), "jumped 75 units|jumped 132 units")

    def test_an_owner_nobody_saw_is_measured_by_its_bodies(self):
        # guest-kills-bandit, 2026-12-20: behind the host's camera, the owner's thrown body counted as standing still.
        path = [0] * 5 + [40 * i for i in range(15)]
        self.assertIsNone(falling(path, path, owner_bones=path, owner_hidden=True))
        self.assertRegex(falling([0] * 6 + [95] * 14, [0] * 5 + [95] * 15, owner_hidden=True), "jumped 95 units")

    def test_a_skeleton_left_behind_its_ragdoll_still_fails(self):
        self.assertRegex(falling([0] * 30, [0] * 5 + [128] * 25), "off its body for 0")


class FrozenGame(unittest.TestCase):
    def test_the_summary_names_each_games_longest_frame(self):
        result = trace([50] * 5, [50] * 5)
        for frame in result.samples["client"][3:]:
            frame["t"] += 586_000
        owner, copy, _ = result.report().splitlines()
        self.assertIn("the longest 16 ms", owner)
        self.assertIn("the longest 602 ms", copy)


class GetUpSnaps(unittest.TestCase):
    def test_a_snap_its_owner_never_has_is_the_copys(self):
        self.assertEqual(len(snapping((), (30,)).copy_snaps("", 1, "client", 2)), 1)

    def test_the_tail_of_its_owners_shake_is_not_the_copys(self):
        # knockdown-front-and-back, 2026-11-11: the owner's limb shook for 170 ms; its copy's last snaps came after the owner's.
        self.assertEqual(snapping((20, 22, 24, 26), (22, 24, 26, 28, 34, 36)).copy_snaps("", 1, "client", 2), [])

    def test_a_shake_just_under_the_snap_size_on_its_owner_is_still_its_owners(self):
        # The owner's bone went back and forth 11 units a frame, its copy's 13: one each side of SNAP.
        self.assertEqual(snapping((20, 22, 24), (22, 24, 26), owner_jump=11, copy_jump=13).copy_snaps("", 1, "client", 2), [])

    def test_a_snap_twice_its_owners_is_the_copys(self):
        self.assertEqual(len(snapping((20,), (22,), owner_jump=13, copy_jump=40).copy_snaps("", 1, "client", 2)), 1)

    def test_a_snap_long_after_its_owners_is_the_copys(self):
        self.assertEqual(len(snapping((10,), (60,)).copy_snaps("", 1, "client", 2)), 1)


class CopyAtRest(unittest.TestCase):
    @staticmethod
    def lying(copy_awake_until, owner_awake_until=10, frames=400):
        result = RagdollTrace(Session(), "fixture", {"": {1: "owner"}, "client": {2: "copy"}})
        result.folder = type("Folder", (), {"name": "fixture"})()
        for game, actor, until in (("", 1, owner_awake_until), ("client", 2, copy_awake_until)):
            result.samples[game] = [{"t": 1_000_000 + i * 16_000, "id": actor, "knock": 0, "head": [0, 0, 30], "pelvis": [0, 0, 0],
                                    "bodies": [{"bone": [0, 0, 0], "position": [0, 0, 0], "motion": 2, "awake": i < until}]}
                                   for i in range(frames)]
        return result

    def test_a_copy_asleep_soon_after_its_owner_is_at_rest(self):
        self.lying(copy_awake_until=40).check_as_owner("", 1, "client", 2)

    def test_a_copy_still_awake_long_after_its_owner_slept_never_rested(self):
        # kill-move-kills-guest, 2026-11-11: steered to its owner's rest with no end, a dead copy never slept.
        with self.assertRaises(TestFailure):
            self.lying(copy_awake_until=400).check_as_owner("", 1, "client", 2)

    def test_a_trace_that_ends_as_its_owner_falls_asleep_says_nothing(self):
        self.lying(copy_awake_until=400, owner_awake_until=390).check_as_owner("", 1, "client", 2)



class MoverSnaps(unittest.TestCase):
    """moves_and_watches' `steady` check (physics-sync.md, "The mover's until its rest")."""

    @staticmethod
    def path(xs):
        return [(i * 0.016, [x, 0.0, 0.0]) for i, x in enumerate(xs)]

    def test_a_fast_slide_slowing_down_is_steady(self):
        self.assertEqual(FlightTrace.snaps(self.path([0, 8, 15, 21, 26, 30, 33, 35, 36, 36, 36])), [])

    def test_a_placed_rest_after_stopping_is_a_snap(self):
        self.assertEqual(FlightTrace.snaps(self.path([0, 5, 9, 12, 12, 12, 22.1, 22.1, 22.1])), [(0.1, 10.1)])


if __name__ == "__main__":
    unittest.main()
