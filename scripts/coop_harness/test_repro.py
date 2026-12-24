"""The repro MCP: follow, goal verbs, scenes and the recorder, without Skyrim."""
import argparse
import contextlib
import itertools
import json
import time
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, Mock, patch

from coop_harness import Session
from coop_harness.actions import play_verbs
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.offline import Failed, offline, polls


class PlayFollow(unittest.TestCase):
    """`play`'s follower (coop_harness/follow.py): the steps it takes as the player it follows moves."""

    def steps(self, path, there, heading=0.0, state=None, every=0.25):
        from coop_harness.follow import FollowState, decide
        state = state or FollowState()
        return state, [decide(state, i * every, here, heading, there) for i, here in enumerate(path)]

    def test_sets_the_follow_once_then_leaves_it_to_the_engine(self):
        state, steps = self.steps([[0, 0, 0], [0, 50, 0], [0, 100, 0]], [0, 1000, 0])
        self.assertEqual(steps[0], "follow")
        state.following = True
        _, steps = self.steps([[0, 150, 0], [0, 200, 0]], [0, 1000, 0], state=state)
        self.assertEqual(steps, ["stay", "stay"])

    def test_no_copy_waits(self):
        from coop_harness.follow import FollowState, decide
        state = FollowState()
        self.assertEqual(decide(state, 0.0, [0, 0, 0], 0.0, None), "wait")
        self.assertEqual(state.gone, 0.0)
        self.assertEqual(decide(state, 1.0, [0, 0, 0], 0.0, [0, 100, 0]), "follow")
        self.assertIsNone(state.gone)

    def test_stuck_behind_takes_path_legs_then_is_placed(self):
        from coop_harness.follow import FollowState, STUCK_SECONDS, UNSTICK_TRIES
        stuck = [[0, 0, 0]] * (int(STUCK_SECONDS / 0.25) + 2)
        _, steps = self.steps(stuck, [0, 1000, 0], state=FollowState(following=True, since=-10.0))
        self.assertEqual(steps[-1], "unstick")
        self.assertEqual(self.steps(stuck, [0, 1000, 0], state=FollowState(following=True, since=-10.0,
                                                                           unsticks=UNSTICK_TRIES))[1][-1], "place")

    def test_a_new_follow_gets_its_time_to_set_off(self):
        from coop_harness.follow import SET_OFF_SECONDS, STUCK_SECONDS, FollowState
        standing = [[0, 0, 0]] * (int(SET_OFF_SECONDS / 0.25) - 1)  # seen on the duo: 2-5 s before it moves
        self.assertGreater(SET_OFF_SECONDS, STUCK_SECONDS)
        _, steps = self.steps(standing, [0, 1000, 0], state=FollowState(following=True, since=0.0))
        self.assertNotIn("unstick", steps)

    def test_running_behind_is_not_stuck(self):
        from coop_harness.follow import STUCK_SECONDS, FollowState
        running = [[0, i * 80, 0] for i in range(int(STUCK_SECONDS / 0.25) + 4)]  # 320 units/s
        _, steps = self.steps(running, [0, 1900, 0], state=FollowState(following=True))
        self.assertNotIn("unstick", steps)
        self.assertNotIn("place", steps)

    def test_left_far_behind_is_placed(self):
        from coop_harness.follow import FAR, FollowState
        _, steps = self.steps([[0, 0, 0]], [0, FAR + 1, 0], state=FollowState(following=True))
        self.assertEqual(steps, ["place"])

    def test_closing_in_forgets_the_path_legs(self):
        from coop_harness.follow import FollowState, decide
        state = FollowState(following=True, unsticks=1)
        decide(state, 0.0, [0, 0, 0], 0.0, [0, 100, 0])
        self.assertEqual(state.unsticks, 0)

    def test_standing_faces_the_copy_now_and_then(self):
        import math
        from coop_harness.follow import FACE_EVERY, FollowState
        state = FollowState(following=True)
        standing = [[0, 0, 0]] * 8  # 2 s
        _, steps = self.steps(standing, [100, 0, 0], heading=0.0, state=state)  # faces north, the copy is east
        self.assertIn("face", steps)
        state.faced = 1.75
        _, steps = self.steps([[0, 0, 0]], [100, 0, 0], state=state)  # right after a turn
        self.assertEqual(steps, ["stay"])
        _, steps = self.steps([[0, 0, 0]] * 8, [100, 0, 0], heading=math.pi / 2, state=FollowState(following=True))
        self.assertNotIn("face", steps)  # already facing it
        self.assertGreater(FACE_EVERY, 0)

    def test_walking_does_not_turn(self):
        from coop_harness.follow import FollowState
        walking = [[0, i * 20, 0] for i in range(8)]  # 80 units/s
        _, steps = self.steps(walking, [100, 300, 0], state=FollowState(following=True))
        self.assertNotIn("face", steps)

    def test_another_floor_is_not_arrived(self):
        from coop_harness.follow import STUCK_SECONDS, FollowState
        stuck = [[0, 0, 1000]] * (int(STUCK_SECONDS / 0.25) + 2)  # on a balcony over the copy
        _, steps = self.steps(stuck, [100, 0, 0], state=FollowState(following=True, since=-10.0, unsticks=1))
        self.assertEqual(steps[-1], "unstick")
        self.assertNotIn("face", steps)

    def test_stop_tries_both_cleanups_and_can_try_again(self):
        from coop_harness.follow import Follower
        ctx, calls = Mock(), []
        def command(instance, request):
            calls.append(request["function"])
            if request["function"] == "ClearKeepOffsetFromActor" and calls.count("ClearKeepOffsetFromActor") == 1:
                raise TestFailure("loading")
        ctx.player_command.side_effect = command
        ctx.player_script_call.side_effect = lambda instance, klass, function, args: calls.append(f"{function}{args}")
        follower = Follower(ctx, "client")
        follower.start()
        with self.assertRaises(TestFailure):
            follower.stop()
        self.assertIn("SetPlayerAIDriven[False]", calls)  # given back even though the clear failed
        self.assertTrue(follower.on)
        follower.stop()
        self.assertFalse(follower.on)
        self.assertEqual(calls.count("ClearKeepOffsetFromActor"), 2)

    def test_heading_error(self):
        import math
        from coop_harness.follow import heading_error
        self.assertAlmostEqual(heading_error([0, 0], 0.0, [0, 10]), 0.0)
        self.assertAlmostEqual(heading_error([0, 0], math.pi / 2, [10, 0]), 0.0)
        self.assertAlmostEqual(heading_error([0, 0], 0.0, [0, -10]), 180.0)
        self.assertAlmostEqual(heading_error([0, 0], math.radians(350), [10, 10]), 55.0)


class GoalVerbs(unittest.TestCase):
    def verb_ctx(self, entries=()):
        ctx = MagicMock()
        ctx.failure = Failed
        trace = ctx.verb_trace.return_value.__enter__.return_value
        trace.entries, trace.dir = list(entries), Path("/traces/x")
        ctx.verb_trace.return_value.__exit__.return_value = False
        ctx.path_probe.return_value = {}  # no engine to probe
        return ctx

    def test_a_trace_sums_up_speeds_and_where_the_player_stood(self):
        from coop_harness.actions.play_verbs import trace_summary
        pos = lambda t, x: {"kind": "pos", "who": "me", "time": t, "pos": [x, 0, 0]}
        moving = [pos(i * 0.25, i * 100.0) for i in range(5)]
        stopped = [pos(1.0 + i * 0.25, 400.0) for i in range(1, 7)]
        again = [pos(2.5 + i * 0.25, 400.0 + i * 100.0) for i in range(1, 4)]
        graph = [{"kind": "graph", "who": "me", "event": f"e{i}"} for i in range(8)]
        summary = trace_summary(moving + stopped + again + graph)
        self.assertEqual(summary["speed"]["max"], 400)
        self.assertEqual(summary["speed"]["min"], 0)
        self.assertEqual(summary["stalls"], [[1.0, 1.5]])
        self.assertEqual(summary["events"], ["e2", "e3", "e4", "e5", "e6", "e7"])
        self.assertEqual(trace_summary([])["stalls"], [])

    def test_a_walk_that_ran_out_of_time_says_why(self):
        from coop_harness.actions.play_verbs import walk_why
        self.assertEqual(walk_why({"closest": 100, "stalls": 2}, 900), "moved_off")
        self.assertEqual(walk_why({"closest": 100, "stalls": 2}, 150), "stalled")
        self.assertEqual(walk_why({"closest": 100, "stalls": 0}, 150), "timeout")

    def test_a_goal_verb_keeps_its_outcome_and_a_failure_carries_it(self):
        from coop_harness.actions.play_verbs import goal, verb_failure
        ctx = self.verb_ctx()

        @goal
        def fine(ctx, instance, target):
            return {"how": "run"}

        @goal
        def blocked(ctx, instance, target):
            raise verb_failure(ctx, "no_path", "no way", closest=300)

        outcome = fine(ctx, "client", "lydia")
        self.assertEqual((outcome["done"], outcome["how"], outcome["game"], outcome["verb"]), (True, "run", "guest", "fine"))
        self.assertIs(ctx.LAST_VERB, outcome)
        with self.assertRaises(Failed) as caught:
            blocked(ctx, "", "lydia")
        report = caught.exception.outcome
        self.assertEqual((report["done"], report["why"], report["closest"], report["failure"]), (False, "no_path", 300, "no way"))
        self.assertIs(ctx.LAST_VERB, report)

    def test_a_refused_path_fails_unless_straight_is_allowed(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.resolve.return_value = 0x837
        ctx.my_position.return_value = [0, 0, 0]
        ctx.place_of.return_value = [500, 0, 0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "refused"
        with self.assertRaises(Failed) as caught:
            PlayerVerbs.walk_to(ctx, "client", "lydia", 100.0, straight=False)
        self.assertEqual(caught.exception.outcome["why"], "no_path")
        ctx.steer_to.assert_not_called()
        ctx.player_script_call.assert_called_with("client", "Game", "SetPlayerAIDriven", [False])

    def test_a_menu_blocks_a_verb_by_name(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.takes_input.return_value = False
        ctx.menus.return_value = {"HUD Menu", "Dialogue Menu"}
        with self.assertRaises(Failed) as caught:
            PlayerVerbs.can_play(ctx, "")
        self.assertEqual(caught.exception.outcome, {"why": "menu_blocked", "menus": ["Dialogue Menu"]})

    def test_talk_goes_on_with_the_open_conversation(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.talking_to.return_value = True
        ctx.dialogue.return_value = {"options": [{"text": "a"}]}
        ctx.pick.return_value = {"picked": "a", "options": ["b"]}
        outcome = PlayerVerbs.talk(ctx, "", "faendal", ["a"])
        ctx.talk_to.assert_not_called()
        self.assertEqual((outcome["said"], outcome["options"]), (["a"], ["b"]))

    def test_use_fails_when_activating_changes_nothing(self):
        from coop_harness.actions import play_verbs
        ctx = self.verb_ctx()
        ctx.use_state.return_value = {"menus": set(), "sit": 0, "cell": 1, "object": {}}
        with patch.object(play_verbs, "USE_SECONDS", 0.05), self.assertRaises(Failed) as caught:
            play_verbs.PlayerVerbs.use(ctx, "", "chest")
        self.assertEqual(caught.exception.outcome["why"], "refused")

    def use_ctx(self, *states):
        ctx = self.verb_ctx()
        ctx.use_state.side_effect = [dict(zip(("menus", "sit", "cell", "object"), state)) for state in states]
        return ctx

    def test_use_on_a_chest_waits_past_its_lid_for_the_menu(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        chest, lid = {"items": {}}, {"items": {}, "lid": 1}
        ctx = self.use_ctx((set(), 0, 1, chest), (set(), 0, 1, lid), (set(), 0, 1, lid), ({"ContainerMenu"}, 0, 1, lid))
        outcome = PlayerVerbs.use(ctx, "", "chest")
        self.assertEqual((outcome["changed"], outcome["menus"]), (["menus", "object"], ["ContainerMenu"]))

    def test_use_on_a_chest_whose_menu_never_opens_is_refused(self):
        from coop_harness.actions import play_verbs
        ctx = self.verb_ctx()
        states = iter([{"menus": set(), "sit": 0, "cell": 1, "object": {"items": {}}}])
        lid = {"menus": set(), "sit": 0, "cell": 1, "object": {"items": {}, "lid": 1}}
        ctx.use_state.side_effect = lambda instance, ref: next(states, lid)
        with patch.object(play_verbs, "USE_SECONDS", 0.05), self.assertRaises(Failed) as caught:
            play_verbs.PlayerVerbs.use(ctx, "", "chest")
        self.assertEqual(caught.exception.outcome["why"], "refused")

    def test_use_on_a_door_is_done_when_only_the_door_moved(self):
        from coop_harness.actions import play_verbs
        ctx = self.verb_ctx()
        states = iter([{"menus": set(), "sit": 0, "cell": 1, "object": {"open": 0}}])
        swung = {"menus": set(), "sit": 0, "cell": 1, "object": {"open": 1}}
        ctx.use_state.side_effect = lambda instance, ref: next(states, swung)
        with patch.object(play_verbs, "USE_SECONDS", 0.05):
            self.assertEqual(play_verbs.PlayerVerbs.use(ctx, "", "door")["changed"], ["object"])

    def test_fight_swings_when_a_moving_target_stays_just_out_of_reach(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.resolve.return_value = 0x837
        rows = iter([False, True, True])  # standing; dead after the swing, read by the loop and the check after it
        ctx.actor_row.side_effect = lambda instance, who: {"state": {"dead": who != 0x14 and next(rows)}}
        ctx.reach.side_effect = TestFailure("closest 125 units")
        self.assertEqual(PlayerVerbs.fight(ctx, "client", "wolf")["swings"], 1)
        ctx.attack.assert_called_once()

    def test_clear_fights_who_it_can_walk_to_first_and_skips_who_a_cut_hides(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xB6DBB, 1900), (0xB6DC0, 2400), (0xB6DC1, 2500)]
        ctx.nearby_shared.return_value = [{"host": h, "guest": h + 1, "name": n} for h, n in
                                          ((0xB6DBB, "below"), (0xB6DC0, "far way"), (0xB6DC1, "short way"))]
        off = {"resolved": False}
        probes = {0xB6DBB: {"built": False, "nodes": 2, "start": off, "goal": off, "linked": False, "obstacles": 6},  # behind a cut
                  0xB6DC0: {"built": True, "way_length": 3200},
                  0xB6DC1: {"built": True, "way_length": 2600}}
        ctx.path_probe.side_effect = lambda instance, ref: probes[ref]
        reachable, cut_off = PlayerVerbs.reachable_hostiles(ctx, "", 2600.0)
        self.assertEqual([m["name"] for m in reachable], ["short way", "far way"])
        self.assertEqual([m["name"] for m, _ in cut_off], ["below"])

    def test_a_guest_keeps_a_far_hostile_with_no_copy_yet_to_walk_near_last(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xB6FE4, 3000), (0xB6CE1, 600)]
        ctx.nearby_shared.return_value = [{"host": 0xB6CE1, "guest": 0xB6CE1, "name": "lookout"}]
        ctx.path_probe.return_value = {"built": True, "path_length": 650}
        reachable, cut_off = PlayerVerbs.reachable_hostiles(ctx, "client", 4000.0)
        self.assertEqual([m["name"] for m in reachable], ["lookout", "B6FE4"])
        self.assertNotIn("guest", reachable[1])  # clear walks near, then finds its copy
        self.assertEqual(cut_off, [])

    def test_clear_keeps_a_failure_that_is_not_about_getting_there(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xB6FE4, 1000)]
        ctx.nearby_shared.return_value = [{"host": 0xB6FE4, "guest": 0xB6FE4, "name": "bandit"}]
        ctx.path_probe.side_effect = [{"built": True}, {"built": False, "nodes": 2, "start": {"resolved": False}, "goal": {"resolved": False}}]
        ctx.actor_row.return_value = {"state": {}}
        down = TestFailure("died fighting it")
        down.outcome = {"why": "player_down"}
        ctx.fight.side_effect = down
        ctx.reachable_hostiles.side_effect = lambda *args: PlayerVerbs.reachable_hostiles(ctx, *args)
        with self.assertRaises(TestFailure) as caught:
            PlayerVerbs.clear(ctx, "")
        self.assertIn("died fighting it", str(caught.exception))

    def test_a_guest_does_not_walk_toward_a_spawned_hostile_by_its_host_id(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.hostiles.return_value = [(0xFF001234, 3000)]
        ctx.nearby_shared.return_value = []
        reachable, cut_off = PlayerVerbs.reachable_hostiles(ctx, "client", 4000.0)
        self.assertEqual(reachable, [])
        self.assertEqual([line for _, line in cut_off], ["no copy in the guest's game yet"])

    def test_clear_turns_to_the_next_hostile_when_one_walks_behind_a_cut_mid_fight(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        alive = {0xB6FDB, 0xB6FE4}
        ctx.hostiles.side_effect = lambda radius, instance: [(h, 1000) for h in sorted(alive)]
        ctx.nearby_shared.return_value = [{"host": h, "guest": h, "name": f"{h:X}"} for h in (0xB6FDB, 0xB6FE4)]
        cut = set()
        ctx.path_probe.side_effect = lambda instance, ref: {"built": False, "nodes": 2, "start": {"resolved": False}, "goal": {"resolved": False}, "linked": False, "obstacles": 6} if ref in cut else {"built": True, "path_length": ref - 0xB6000}
        ctx.actor_row.return_value = {"state": {}}
        def fight(instance, handle):
            target = ctx.name_handle.call_args[0][1]["host"]
            if target == 0xB6FDB:  # it patrols past the invisible wall as the player comes
                cut.add(target)
                stalled = TestFailure("did not reach it in a straight line")
                stalled.outcome = {"why": "stalled"}
                raise stalled
            alive.discard(target)
        ctx.fight.side_effect = fight
        ctx.reachable_hostiles.side_effect = lambda *args: PlayerVerbs.reachable_hostiles(ctx, *args)
        outcome = PlayerVerbs.clear(ctx, "")
        self.assertEqual(outcome["killed"], ["B6FE4"])
        self.assertEqual(outcome["skipped"], ["B6FDB"])

    def test_fight_stops_when_the_player_falls(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = self.verb_ctx()
        ctx.resolve.return_value = 0x837
        ctx.actor_row.side_effect = lambda instance, who: {"state": {"dead": who == 0x14}}
        with self.assertRaises(Failed) as caught:
            PlayerVerbs.fight(ctx, "", "wolf")
        self.assertEqual(caught.exception.outcome["why"], "player_down")
        ctx.attack.assert_not_called()


class ActivateAims(unittest.TestCase):
    """activate_ref on reference 7 at (100, 0, 0). Each aim scripts what the crosshair then reads, 50 ms apart."""

    def activate(self, *aims, dead=False, parts=9, closer=None):
        now, crosshair, did = 0, itertools.repeat(0), []
        scripted = iter(aims)

        def act(_, spec):
            nonlocal crosshair
            did.append(spec["turn"]["face"] if "turn" in spec else "press")
            if "turn" in spec:
                reads = next(scripted, [0])
                crosshair = itertools.chain(reads, itertools.repeat(reads[-1]))

        def camera(_):
            nonlocal now
            now += 0.05
            return dict(state=0, crosshair=next(crosshair))

        ctx = Mock(failure=Failed, act=act, camera=camera, wait_for=polls(10))
        ctx.actor_row.return_value = dict(state=dict(dead=dead))
        ctx.reach.return_value = closer or {}
        ctx.place_of.return_value, ctx.my_position.return_value = [100, 0, 0], [0, 0, 0]
        ctx.ragdoll_of.return_value = [dict(position=[110 + n, 5, 10]) for n in range(parts)]
        ctx.crosshair_stays = lambda *args: play_verbs.PlayerVerbs.crosshair_stays(ctx, *args)
        with patch.object(play_verbs, "time", Mock(monotonic=lambda: now)):
            try:
                play_verbs.PlayerVerbs.activate_ref(ctx, "", 7, "horse")
            except Failed as error:
                did.append((str(error), error.outcome["why"]))
        self.assertLessEqual({c.args[1] for c in ctx.reach.call_args_list}, {7})  # "horse" is only its name in a message
        return did

    def test_a_crosshair_that_slips_off_is_not_pressed_on(self):
        self.assertEqual(self.activate([7, 7, 0], [7]), [7, [100, 0, 100], "press"])

    def test_a_corpse_is_looked_for_where_its_body_lies(self):
        self.assertEqual(self.activate([0], [7], dead=True), [[110, 5, 10], [114, 5, 10], "press"])

    def test_a_corpse_without_ragdoll_parts_is_looked_for_at_its_reference(self):
        self.assertEqual(self.activate([7], dead=True, parts=0), [7, "press"])

    def test_a_player_without_a_prompt_steps_closer_and_looks_again(self):
        looked = self.activate(*[[0]] * 5, [7], closer=dict(moved=46))
        self.assertEqual((len(looked), looked[-2:]), (7, [7, "press"]))

    def test_nothing_is_pressed_when_no_aim_holds(self):
        *looked, (text, why) = self.activate()
        self.assertEqual(len(looked), 5)
        self.assertNotIn("press", looked)
        self.assertEqual((text, why), ("[host] the crosshair does not stay on horse: 100 units off", "out_of_reach"))
        self.assertEqual(self.activate(*[[9]] * 5)[-1], ("[host] 9 is between the player and horse", "blocked"))


class McpDuo(unittest.TestCase):
    def test_crash_history_resets_on_a_new_hold_only(self):
        from coop_harness import mcp_tools
        session = MagicMock(REPRO_RECORDING=None)
        session.games = [argparse.Namespace(name=""), argparse.Namespace(name="client")]
        session.crash_logs.side_effect = lambda name: {f"old-{name or 'host'}.log"}
        booting = Mock()
        booting.poll.return_value = None
        with patch.object(mcp_tools, "session", session), patch.object(mcp_tools, "duo", {"process": booting}):
            session.duo_lock.return_value = None  # not held: another run's crashes are not this one's
            mcp_tools.duo_start()
            self.assertEqual(session.KNOWN_CRASHES, {"": {"old-host.log"}, "client": {"old-client.log"}})
            session.KNOWN_CRASHES = {"": set(), "client": set()}  # this run's crash, not yet reported
            session.duo_lock.return_value = argparse.Namespace(role="holder")
            mcp_tools.duo_start()  # asked again during the boot
            self.assertEqual(session.KNOWN_CRASHES, {"": set(), "client": set()})


class Scenes(unittest.TestCase):
    def actor(self, name, session_id, x, role="own", player=False):
        return {"identity": {"name": name}, "mod": {"session_id": session_id}, "role": role, "player": player,
                "placement": {"position": [x, 0, 0]}}

    def test_handles_pair_the_games_by_session_and_number_shared_names(self):
        from coop_harness.actions import repro
        host = {"100": self.actor("Whiterun Guard", 1, 900), "101": self.actor("Whiterun Guard", 2, 100),
                "102": self.actor("Faendal", 3, 500), "103": self.actor("Alone", 4, 10),
                "20": self.actor("Hero", 5, 0, player=True)}
        guest = {"500": self.actor("Whiterun Guard", 1, 900, "copy"), "501": self.actor("Whiterun Guard", 2, 100, "copy"),
                 "102": self.actor("Faendal", 3, 500, "copy"), "20": self.actor("Friend", 6, 0, player=True)}
        named = repro.name_handles(repro.shared_actors(host, guest, [0, 0, 0]))
        self.assertEqual(list(named), ["whiterun_guard", "faendal", "whiterun_guard_2"])
        self.assertEqual((named["whiterun_guard"]["host"], named["whiterun_guard"]["guest"]), (101, 501))

    def test_a_handle_follows_its_copy_and_never_a_reused_id(self):
        from coop_harness.actions.repro import current_copies
        host = {"100": self.actor("Lydia", 7, 0), "20": self.actor("Hero", 1, 0, player=True)}
        wolf_on_the_old_id = {"500": self.actor("Wolf", 9, 0, "copy")}
        handles = {"lydia": {"host": 100, "guest": 500}, "host_player": {"host": 20, "guest": 300}, "chest": {"host": 1, "guest": 2}}
        fresh = current_copies(handles, host, wolf_on_the_old_id)
        self.assertEqual(fresh["lydia"], {"host": 100})  # gone from the guest: not the wolf
        self.assertEqual(fresh["host_player"], handles["host_player"])
        self.assertEqual(fresh["chest"], handles["chest"])
        back = {**wolf_on_the_old_id, "600": self.actor("Lydia", 7, 0, "copy")}
        self.assertEqual(current_copies(handles, host, back)["lydia"], {"host": 100, "guest": 600})

    def test_a_scene_shows_what_differs_at_its_start_and_only_new_differences_fail(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.scene_start.return_value = {"guard level": "Whiterun Guard: level 1000 vs 1"}
        ctx.check_world.return_value = {"318D5": {"collision FishControllerRotation": "a vs b"}}
        ctx.name_nearby.return_value = {}
        started = ReproActions.scene(ctx, at="coc Riverwood")
        self.assertEqual(started["disagree"], ["Whiterun Guard: level 1000 vs 1"])
        self.assertEqual(ctx.SCENE_KNOWN, {"guard level"})
        self.assertEqual(ctx.SCENE_KNOWN_WORLD, {("318D5", "collision FishControllerRotation")})  # the place's own
        ctx.go_far.assert_called_with("", "coc Riverwood")
        ctx.pin_world.assert_called_once()

    def test_known_differences_are_left_out_of_the_lasting_ones(self):
        from coop_harness.observations import Observations
        ctx = Mock()
        ctx.find_desyncs.return_value = [("guard level", "old"), ("lydia hands", "new")]
        self.assertEqual(Observations.lasting_desyncs(ctx, samples=2, interval=0, known={"guard level"}), {"lydia hands": "new"})
        self.assertEqual(Observations.lasting_desyncs(ctx, samples=1, interval=0, known={"guard level", "lydia hands"}), {})

    def test_a_scene_is_remembered_for_a_recording_started_after_it(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.scene_start.return_value = {}
        ctx.check_world.return_value = {}
        ctx.name_nearby.return_value = {"faendal": 300}
        self.assertEqual(ReproActions.scene(ctx, save="Late", at="coc Riverwood")["named"], {"faendal": 300})
        self.assertEqual(ctx.REPRO_PLACE, {"save": "Late", "at": "coc Riverwood", "pin": True})
        ctx.needs_save.assert_called_with("Late")

    def test_unstage_leaves_an_item_a_player_picked_up(self):
        from coop_harness.actions.repro import ReproActions
        staged = [("object", 0xFF000801), ("guest-object", 0xFF000834)]
        ctx = Mock()
        ctx.staged.return_value = staged
        ctx.world_state.side_effect = lambda game, ids: {} if game == "client" else {ids[0]: {}}
        ReproActions.unstage(ctx)
        ctx.console_on.assert_any_call("", "FF000801.disable")
        self.assertNotIn(("client", "FF000834.disable"), [c.args for c in ctx.console_on.call_args_list])
        self.assertEqual(staged, [])

    def test_unstage_takes_back_only_the_staged_surplus(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.staged.return_value = [("item", ("", "12EB7", 1)), ("item", ("client", "A", 1))]
        ctx.staged_item_count.side_effect = lambda game, code: 3 if game == "" else 1  # host: 2 above; guest: spent
        ReproActions.unstage(ctx)
        calls = [c.args for c in ctx.console_on.call_args_list]
        self.assertIn(("", "player.removeitem 12EB7 2"), calls)
        self.assertFalse([c for c in calls if c[0] == "client" and "removeitem" in c[1]])

    def test_pinning_keeps_the_scale_to_put_back(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(REPRO_PIN=None)
        ctx.calendar.return_value = {"scale": 20}
        ctx.game_state.return_value = {"weather": 0x81A}
        ReproActions.pin_world(ctx)
        ctx.console_on.assert_any_call("", "fw 81A")
        ctx.console_on.assert_called_with("", "set timescale to 0")
        ctx.calendar.return_value = {"scale": 0}
        ReproActions.pin_world(ctx)  # pinned twice: the scale before the first
        ReproActions.unpin_world(ctx)
        ctx.console_on.assert_called_with("", "set timescale to 20")
        self.assertIsNone(ctx.REPRO_PIN)

    def spot_ctx(self, floor, sight=None):
        ctx = Mock()
        ctx.failure = Failed
        ctx.my_position.return_value = [75000.0, 0.0, 100.0]
        ctx.stage_spot.return_value = [0.0, 0.0, 0.0]
        ctx.player_snapshot.return_value = {"placement": {"rotation": [0, 0, 0.0]}}
        ctx.player_command.side_effect = [{"ray": sight or {"hit": False}}]
        ctx.floor_beneath.return_value = floor
        return ctx

    def test_stage_stands_ahead_of_the_host_when_the_party_left_home(self):
        from coop_harness.actions.repro import ReproActions
        ctx = self.spot_ctx(90)
        self.assertEqual(ReproActions.scene_spot(ctx), [75000.0, 250.0, 90])

    def test_stage_refuses_a_spot_with_no_floor_or_out_of_sight(self):
        from coop_harness.actions.repro import ReproActions
        with self.assertRaisesRegex(Failed, "no floor"):
            ReproActions.scene_spot(self.spot_ctx(None))
        with self.assertRaisesRegex(Failed, "between"):
            ReproActions.scene_spot(self.spot_ctx(0, {"hit": True}))

    def test_stage_keeps_the_home_stage_at_home(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.my_position.return_value = [100.0, 0.0, 0.0]
        ctx.stage_spot.return_value = [300.0, 0.0, 0.0]
        self.assertEqual(ReproActions.scene_spot(ctx), [300.0, 0.0, 0.0])
        ctx.player_command.assert_not_called()

    def test_a_story_saves_home_has_its_stage_on_the_hill_not_at_the_hosts_height(self):
        from coop_harness.actions.repro import ReproActions
        ctx = self.spot_ctx(181)
        ctx.my_position.return_value, ctx.stage_spot.return_value = [100.0, 0.0, 100.0], [300.0, 0.0, 100.0]
        ctx.load_home.return_value = {"cell_name": None}
        self.assertEqual(ReproActions.scene_spot(ctx), [300.0, 0.0, 181])
        bare = self.spot_ctx(None)
        bare.my_position.return_value, bare.stage_spot.return_value = [100.0, 0.0, 100.0], [300.0, 0.0, 100.0]
        bare.load_home.return_value = {"cell_name": None}
        with self.assertRaisesRegex(Failed, "no floor"):
            ReproActions.scene_spot(bare)

    def test_observe_shows_only_what_changed_after_the_first_look(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(spec=["handles", "read_handle", "refresh_handles"])
        ctx.handles.return_value = {"lydia": {}}
        host = {"placement.position": [0, 0, 0], "ai_state.package": 1, "ai.follow_target": 20, "state.dead": False}
        guest = {"placement.position": [30, 40, 0], "ai_state.package": 2, "ai.follow_target": 0, "state.dead": False}
        ctx.read_handle.return_value = {"host": host, "guest": guest}
        first = ReproActions.watch(ctx, ["lydia"])["lydia"]
        self.assertEqual(first["host"], host)
        self.assertEqual(first["apart"], 50)
        self.assertEqual(first["differs"], {"ai_state.package": [1, 2]})  # a copy's own AI and its place aren't compared
        ctx.read_handle.return_value = {"host": {**host, "state.dead": True}, "guest": guest}
        later = ReproActions.watch(ctx, ["lydia"])["lydia"]
        self.assertEqual((later["host"], later["guest"]), ({"state.dead": [False, True]}, {}))

    def test_observe_names_the_handles_it_knows(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(spec=["handles", "failure", "refresh_handles"])
        ctx.handles.return_value = {"lydia": {}}
        ctx.failure = Failed
        with self.assertRaisesRegex(Failed, "known: lydia"):
            ReproActions.watch(ctx, ["bandit"])

    def test_a_snapshot_reads_brief_unless_asked_for_all(self):
        from coop_harness.actions.repro import brief
        row = {"identity": {"name": "Lydia"}, "placement": {"position": [1.4, 2.6, 3.0]}, "graph": {"Speed": 1.0}}
        self.assertEqual(brief(row), {"identity.name": "Lydia", "placement.position": [1, 3, 3]})
        self.assertEqual(brief(row, full=True)["graph.Speed"], 1.0)

    def expect_ctx(self):
        from coop_harness.actions.repro import ReproActions
        from coop_harness.runtime import Runtime
        ctx = Mock()
        ctx.failure = Failed
        ctx.games = ()
        ctx.wait_for = lambda *args, **kw: Runtime.wait_for(ctx, *args, **kw)
        ctx.expect_actor = lambda *args: ReproActions.expect_actor(ctx, *args)  # the real check, through ctx
        ctx.handles.return_value = {}
        ctx.resolve.return_value = 1
        return ctx, ReproActions

    def test_expect_items_compares_what_both_games_hold(self):
        ctx, actions = self.expect_ctx()
        ctx.container_items.side_effect = [{0xF: 5}, {}]
        ctx.item_differences.return_value = "F: 5 (host) vs 0 (guest)"
        with self.assertRaisesRegex(Failed, "5 \\(host\\) vs 0"):
            actions.expect(ctx, "chest", "items")
        ctx.item_differences.assert_called_with({0xF: 5}, {}, "host", "guest")

    def test_expect_actor_reads_a_field_of_the_snapshot(self):
        ctx, actions = self.expect_ctx()
        ctx.worlds.return_value = ({"20": {}, "1": {"ai": {"follow_target": 20}}},
                                   {"20": {}, "1": {"ai": {"follow_target": 0}}})
        self.assertEqual(actions.expect(ctx, "lydia", "actor", game="host", field="ai.follow_target", value="set"),
                         {"ai.follow_target": {"host": 20}})
        with self.assertRaisesRegex(Failed, "follow_target"):
            actions.expect(ctx, "lydia", "actor", game="guest", field="ai.follow_target", value="set")
        with self.assertRaisesRegex(Failed, "the same in both"):
            actions.expect(ctx, "lydia", "actor", field="ai.follow_target")

    def test_expect_stands_judges_only_a_standing_player(self):
        ctx, actions = self.expect_ctx()
        ctx.expect_stands = lambda *args: actions.expect_stands(ctx, *args)
        standing = {"player": True, "state": {}, "placement": {}, "pose": {"floor_gap": 0.0, "pelvis": 71.0, "head": 120.0},
                    "ragdoll": {"bodies": 18, "in_world": 0}}
        lifted = {**standing, "pose": {"floor_gap": 0.0, "pelvis": 2100.0, "head": 2150.0}}
        for row, why in ((standing, None),
                         ({**lifted, "player": False}, "not a player"),
                         ({**lifted, "state": {"sit_sleep": 3}}, "not standing: seated 3"),
                         ({**lifted, "state": {"dead": True}}, "not standing: dead"),
                         ({**standing, "pose": None}, "no pose reading"),
                         (lifted, "skeleton lifted"),
                         ({**standing, "ragdoll": {"bodies": 18, "in_world": 18}}, "18 bodies still in the physics world")):
            ctx.worlds.return_value = ({"20": {}}, {"20": {}, "1": row})
            if why is None:
                self.assertEqual(actions.expect(ctx, "guest_player", "stands", game="guest"), {"stands": ["guest"]})
            else:
                with self.assertRaisesRegex(Failed, why):
                    actions.expect(ctx, "guest_player", "stands", game="guest")

    def test_expect_faces_measures_the_heading_against_the_bearing(self):
        import math
        from coop_harness.actions.repro import facing_off
        self.assertAlmostEqual(facing_off([0, 0, 0], math.pi / 2, [100, 0, 0]), 0, places=3)  # facing east, the target east
        self.assertAlmostEqual(facing_off([0, 0, 0], math.pi / 2, [-100, 0, 0]), 180, places=3)  # behind
        self.assertAlmostEqual(facing_off([0, 0, 0], 0.0, [100, 100, 0]), 45, places=3)
        ctx, actions = self.expect_ctx()
        ctx.expect_faces = lambda *args: actions.expect_faces(ctx, *args)
        rows = {1: {"placement": {"position": [0, 0, 0], "rotation": [0, 0, math.pi / 2]}}, 2: {"placement": {"position": [-100, 0, 0]}}}
        ctx.resolve.side_effect = lambda value, game: 1 if value == "lydia" else 2
        world = {"20": {}, "1": rows[1], "2": rows[2]}
        ctx.worlds.return_value = (world, world)
        with self.assertRaisesRegex(Failed, "180.0 degrees|180.0}"):
            actions.expect(ctx, "lydia", "faces", within=20, of="guest_player")

    def test_a_held_key_is_spelt_as_xdotool_reads_it(self):
        from unittest.mock import patch
        from coop_harness.actions.input import InputActions
        ctx = Mock()
        ctx.game_window.return_value = ({}, "7")
        with patch("subprocess.run") as run, patch("time.sleep"):
            InputActions.hold_key(ctx, "client", "tab", 0.1)
            InputActions.hold_key(ctx, "client", "r", 0.1)
        sent = [call.args[0][1:] for call in run.call_args_list if call.args[0][1] in ("keydown", "keyup")]
        self.assertEqual(sent, [["keydown", "Tab"], ["keyup", "Tab"], ["keydown", "r"], ["keyup", "r"]])

    def test_expect_actor_takes_a_handle_as_a_target_in_each_game(self):
        ctx, actions = self.expect_ctx()
        ctx.handles.return_value = {"guest_player": {"host": 0xFF000829, "guest": 0x14}}
        rows = {0xFF000829: {"mod": {"session_id": 2}}, 0x14: {"mod": {"session_id": 2}}, 7: {"ai_state": {"head_track": ["session 2"]}}}
        ctx.worlds.side_effect = lambda **kw: tuple({str(k): v for k, v in rows.items()} for _ in range(2))
        ctx.resolve.side_effect = lambda value, game: 7 if value == "lydia" else ctx.handles()[value][game]
        self.assertEqual(actions.expect(ctx, "lydia", "actor", field="ai_state.head_track", value="guest_player"),
                         {"ai_state.head_track": {"host": ["session 2"], "guest": ["session 2"]}})
        rows[7] = {"ai_state": {"head_track": ["session 1"]}}
        with self.assertRaisesRegex(Failed, "session 1"):
            actions.expect(ctx, "lydia", "actor", field="ai_state.head_track", value="guest_player")

    def test_expect_agree_is_about_the_handle_unless_all(self):
        ctx, actions = self.expect_ctx()
        ctx.handles.return_value = {"lydia": {"host": 0xA2C8E}}
        ctx.check_desync.return_value = ["Lydia [host 000A2C8E, sid 3]: health", "Wolf [host 00000999, sid 4]: pose"]
        ctx.check_world.return_value = {}
        with self.assertRaisesRegex(Failed, "Lydia"):
            actions.expect(ctx, "lydia", "agree")
        ctx.handles.return_value = {"bandit": {"host": 0x111}}
        self.assertEqual(actions.expect(ctx, "bandit", "agree"), {"agree": True, "notes": []})
        with self.assertRaisesRegex(Failed, "Wolf"):
            actions.expect(ctx, "all", "agree")

    def test_expect_agree_runs_the_world_check_on_the_handle(self):
        ctx, actions = self.expect_ctx()
        ctx.check_desync.return_value = []
        ctx.check_world.return_value = {"C2CE8 (CONT C2CDD)": {"pose": "DoorLeft turned differently"},
                                        "111 (DOOR 222)": {"open_state": "1 vs 3"}}
        ctx.handles.return_value = {"chest": {"host": 0xC2CE8, "guest": 0xC2CE8}}
        with self.assertRaisesRegex(Failed, "DoorLeft"):
            actions.expect(ctx, "chest", "agree")
        ctx.handles.return_value = {"barrel": {"host": 0xC2CE, "guest": 0xC2CE}}
        self.assertEqual(actions.expect(ctx, "barrel", "agree"), {"agree": True, "notes": []})
        ctx.check_world.return_value = {"created CONT C2CDD at (1, 2, 3) (FF000842 on host)": {"pose": "DoorLeft turned differently"}}
        ctx.handles.return_value = {"placed": {"host": 0xFF000842, "guest": 0xFF000901}}
        with self.assertRaisesRegex(Failed, "DoorLeft"):
            actions.expect(ctx, "placed", "agree")

    def test_expect_actor_waits_up_to_its_seconds(self):
        ctx, actions = self.expect_ctx()
        readings = iter([0, 0, 20])
        ctx.worlds.side_effect = lambda **kw: ({"20": {}}, {"20": {}, "1": {"ai": {"follow_target": next(readings)}}})
        self.assertEqual(actions.expect(ctx, "lydia", "actor", game="guest", field="ai.follow_target", value="set", seconds=5),
                         {"ai.follow_target": {"guest": 20}})

    def test_an_expected_false_or_zero_survives_the_export(self):
        from coop_harness.actions import repro
        for value in (False, 0):
            entries = [{"tool": "expect", "ok": False,
                        "args": {"name": "wolf", "check": "actor", "game": "host", "field": "state.dead", "value": value}}]
            namespace = {}
            exec(compile(repro.export_scenario(entries, "x", "doc", []), "recorded", "exec"), namespace)
            ctx = Mock()
            namespace["run"](ctx)
            self.assertIs(ctx.expect.call_args.kwargs["value"], value)

    def test_a_reset_forgets_the_scene_for_the_next_recording(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(REPRO_PLACE={"at": "coc Riverwood"}, SCENE_KNOWN={"guard level"}, REPRO_SEEN={"lydia": {}})
        ReproActions.forget_scene(ctx)
        self.assertEqual((ctx.REPRO_PLACE, ctx.SCENE_KNOWN, ctx.REPRO_SEEN), (None, set(), {}))

    def test_a_goal_recording_exports_with_its_scene(self):
        from coop_harness.actions import repro
        entries = [{"tool": "scene", "args": {"save": "Late", "at": "coc Riverwood", "pin": True}, "ok": True},
                   {"tool": "stage", "args": {"spec": {"npcs": [{"name": "wolf", "base": "23ABE"}]}}, "ok": True},
                   {"tool": "go_to", "args": {"game": "host", "target": "wolf"}, "ok": True},
                   {"tool": "fight", "args": {"game": "host", "target": "wolf"}, "ok": False},
                   {"tool": "expect", "args": {"name": "all", "check": "agree"}, "ok": False}]
        code = repro.export_scenario(entries, "scene-repro", "doc", ["recorded"])
        namespace = {}
        exec(compile(code, "recorded", "exec"), namespace)
        self.assertIn("scene", namespace["TAGS"])
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls], ["scene", "stage", "go_to", "expect", "unstage"])
        ctx.scene.assert_called_with(save="Late", at="coc Riverwood", pin=True)

    def test_a_scene_flow_is_run_only_by_name_and_alone(self):
        session = Session()
        self.addCleanup(session.close)
        session.registry.add("place", ["scene"], lambda session: None)
        self.assertEqual(session.registry["place"].fixture, "scene")
        self.assertNotIn("place", session.scenario_names([], None))
        self.assertEqual(session.scenario_names(["place"], None), ["place"])
        self.assertEqual(session.registry["faendal-letter"].fixture, "scene")


class Repro(unittest.TestCase):
    def test_props_compare_each_copy_with_its_owner(self):
        from coop_harness.actions.repro import props_differences
        def row(role, sid, props, has_3d=True, name="Hilde"):
            return {"role": role, "mod": {"session_id": sid}, "identity": {"name": name},
                    "placement": {"has_3d": has_3d}, "state": {"anim_objects": props}}
        host = {"world": {"218420": row("own", 30, [[468903, True]]), "1": row("own", 31, [], name="Hod"),
                          "2": row("own", 32, [[409857, False]], name="Embry")}}
        guest = {"world": {"9": row("copy", 30, []), "8": row("copy", 31, []),
                           "7": row("copy", 32, [], has_3d=False)}}
        apart, compared = props_differences(host, guest)
        self.assertEqual(apart, {"Hilde 00035534": ([(468903, True)], [])})  # Embry's copy has no 3D: not compared
        self.assertEqual(compared, 1)
        guest["world"]["9"]["state"]["anim_objects"] = [[468903, True]]
        self.assertEqual(props_differences(host, guest), ({}, 1))

    def test_a_placed_object_is_the_new_one_of_its_base(self):
        from coop_harness.actions.repro import ReproActions
        old, soldiers, trap = {1: dict(base=0x7144D)}, {2: dict(base=0x12EB7)}, {3: dict(base=0x7144D)}
        ctx = Mock(wait_for=polls(3))
        ctx.new_object = lambda base: ReproActions.new_object(ctx, base)
        ctx.death_state.return_value = {"down": False}
        ctx.player_command.return_value = {"type": 24}  # an activator: no bag holds it
        ctx.world_state.side_effect = [{}, old, old | soldiers, old | soldiers | trap, trap]
        ctx.twin_in.return_value = 9
        self.assertEqual(ReproActions.place_object(ctx, "7144D"), dict(host=3, guest=9))

    def test_a_new_item_is_dropped_never_made_inside_the_player(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(wait_for=polls(1))
        ctx.death_state.return_value = {"down": False}
        ctx.drop_one = lambda instance, item: ReproActions.drop_one(ctx, instance, item)
        ctx.player_command.side_effect = lambda game, request: {"form": {"type": 32}, "drop": {"object": 7}}[request["cmd"]]
        ctx.item_count.return_value = 1
        ctx.world_state.return_value = {7: dict(base=0x747FB)}
        self.assertEqual(ReproActions.new_object(ctx, 0x747FB), 7)
        ctx.console_on.assert_called_once_with("", "player.additem 747FB 1")

    def test_a_dead_host_places_nothing_and_says_so(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock(failure=AssertionError)
        ctx.death_state.return_value = {"down": True}
        with self.assertRaisesRegex(AssertionError, "the host's player is dead"):
            ReproActions.new_object(ctx, 0x747FB)
        ctx.console_on.assert_not_called()

    def test_a_recording_exports_as_a_scenario_keeping_its_failing_expect(self):
        from coop_harness.actions import repro
        entries = [
            {"tool": "duo_start", "args": {}, "ok": True},
            {"tool": "stage", "args": {"spec": {"objects": [{"name": "sword", "base": "12EB7"}]}}, "ok": True},
            {"tool": "world_freeze", "args": {"frozen": True}, "ok": True},
            {"tool": "press", "args": {"game": "guest", "key": "r", "seconds": 0.2}, "ok": True},
            {"tool": "console", "args": {"game": "host", "line": "bad"}, "ok": False},
            {"tool": "observe", "args": {"names": ["sword"]}, "ok": True},
            {"tool": "expect", "args": {"name": "sword", "check": "same_place", "within": 5.0}, "ok": False},
        ]
        code = repro.export_scenario(entries, "guest-drop-repro", "The guest's dropped sword.", ["recorded"])
        namespace = {}
        exec(compile(code, "recorded", "exec"), namespace)
        self.assertEqual(namespace["NAME"], "guest-drop-repro")
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls],
                         ["stage", "freeze_world", "hold_key", "expect", "unstage"])
        ctx.hold_key.assert_called_with("client", "r", 0.2)

    def test_player_verbs_record_as_their_session_calls(self):
        from coop_harness.actions import repro
        entries = [{"tool": "go_to", "args": {"game": "guest", "target": "lydia", "within": 120.0}, "ok": True},
                   {"tool": "talk", "args": {"game": "guest", "target": "lydia", "say": ["follow me", "2"]}, "ok": True},
                   {"tool": "leave_dialogue", "args": {}, "ok": True},
                   {"tool": "menu", "args": {"game": "host", "name": "InventoryMenu", "show": True}, "ok": True}]
        namespace = {}
        exec(compile(repro.export_scenario(entries, "talk-repro", "doc", []), "recorded", "exec"), namespace)
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls], ["go_to", "talk", "close_dialogues", "menu", "unstage"])
        ctx.go_to.assert_called_with("client", "lydia", 120.0, False, False)
        ctx.talk.assert_called_with("client", "lydia", ["follow me", 2])

    def test_walk_to_runs_straight_when_the_engine_finds_no_path(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x837
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [650.0, 0.0, 0.0]
        ctx.is_actor.return_value = True
        ctx.follow_run.return_value = "stalled"
        ctx.path_leg.return_value = "refused"
        ctx.path_probe.return_value = {}
        outcome = PlayerVerbs.walk_to(ctx, "client", "lydia", 150.0)
        self.assertFalse(outcome["pathed"])
        self.assertEqual(outcome["probe"], "no path probe")  # the engine's view goes with the straight run
        ctx.steer_to.assert_called_with("client", "lydia", 150.0)
        ctx.player_script_call.assert_called_with("client", "Game", "SetPlayerAIDriven", [False])

    def test_a_recording_started_after_staging_starts_from_the_scene(self):
        from coop_harness.actions import repro
        session = Session()
        self.addCleanup(session.close)
        session.REPRO_SCENE = [{"npcs": [{"name": "lydia", "base": "0xA2C8E"}]}]
        session.booted_save = Mock(return_value=None)
        with tempfile.TemporaryDirectory() as folder, patch.object(repro, "RECORDINGS", Path(folder)):
            path = Path(session.record_start("walk"))
            session.record_call("walk_to", {"game": "guest", "target": "lydia"}, True)
            entries = [json.loads(line) for line in path.read_text().splitlines()]
        self.assertEqual([e["tool"] for e in entries], ["stage", "walk_to"])
        self.assertEqual(entries[0]["args"]["spec"]["npcs"][0]["name"], "lydia")

    def answered(self, line, *readings, menus=()):
        """The host picks a line from the first reading of its menu. The last reading stays."""
        from coop_harness.actions.play_verbs import PlayerVerbs
        listed = dict(speaker_talking=False, current_info=0, open=True, swf=dict(state=1, allow_progress=1, cursor_index=0),
                      options=[dict(topic=7, info=8, text="a"), dict(topic=7, info=9, text="What have you got for sale?")])
        rows = [listed, listed, *(dict(listed, **row) for row in readings)]
        ctx = offline()
        ctx.dialogue.side_effect = lambda instance: rows.pop(0) if len(rows) > 1 else rows[0]
        ctx.menus.return_value = set(menus)
        return ctx, PlayerVerbs.pick(ctx, "", line)

    def test_pick_waits_for_the_response(self):
        for line in ("SALE", 1):
            ctx, answer = self.answered(line, dict(current_info=9), {})
            self.assertEqual(answer, dict(picked="What have you got for sale?", options=["a", "What have you got for sale?"]))
            ctx.pick_with_keys.assert_called_once_with("", 7, 9)  # real input, as a player

    def test_a_pick_that_opens_a_menu_is_answered(self):
        for menu in ("BarterMenu", "Training Menu"):
            with self.subTest(menu=menu):
                _, answer = self.answered("sale", menus=("Dialogue Menu", menu))
                self.assertEqual(answer, dict(picked="What have you got for sale?", menu=menu))

    def test_a_line_that_is_not_listed_is_not_picked(self):
        for line in ("goodbye", 2, -1):
            with self.subTest(line=line), self.assertRaisesRegex(TestFailure, "no line like"):
                self.answered(line)

    def test_a_late_save_flow_exports_with_its_save_and_without_reads(self):
        from coop_harness.actions import repro
        entries = [{"tool": "needs_save", "args": {"save": "LateX"}, "ok": True},
                   {"tool": "travel", "args": {"game": "host", "command": "coc Riverwood"}, "ok": True},
                   {"tool": "console", "args": {"game": "host", "line": "getstage FreeformRiverwood01"}, "ok": True},
                   {"tool": "harness", "args": {"game": "host", "request": {"cmd": "dialogue"}}, "ok": True},
                   {"tool": "talk", "args": {"game": "host", "target": "faendal", "say": ["0"]}, "ok": True},
                   {"tool": "expect", "args": {"name": "FreeformRiverwood01", "check": "stage", "value": [10]}, "ok": True}]
        namespace = {}
        exec(compile(repro.export_scenario(entries, "letter", "doc", []), "recorded", "exec"), namespace)
        ctx = Mock()
        namespace["run"](ctx)
        self.assertEqual([c[0] for c in ctx.method_calls], ["needs_save", "go_far", "talk", "expect", "unstage"])
        ctx.talk.assert_called_with("", "faendal", [0])
        self.assertIn("late-save", namespace["TAGS"])
        ctx.expect.assert_called_with("FreeformRiverwood01", "stage", value=[10])

    def test_walk_to_walks_round_what_stops_a_run(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.path_probe.return_value = {}
        ctx.resolve.return_value = 0x1348C
        places = iter([[0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [600.0, 0.0, 0.0], [990.0, 0.0, 0.0], [990.0, 0.0, 0.0]])
        ctx.my_position.side_effect = lambda instance: next(places)
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = True
        ctx.follow_run.side_effect = ["stalled", "arrived"]
        ctx.path_leg.return_value = "done"
        outcome = PlayerVerbs.walk_to(ctx, "", "faendal", 150.0)
        self.assertEqual((outcome["pathed"], outcome["runs"], outcome["legs"]), (True, 2, 1))
        ctx.steer_to.assert_not_called()

    def test_walk_to_paths_to_an_object(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.path_probe.return_value = {}
        ctx.resolve.return_value = 0x5000
        places = iter([[0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [950.0, 0.0, 0.0], [950.0, 0.0, 0.0]])
        ctx.my_position.side_effect = lambda instance: next(places)
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "arrived"
        self.assertEqual(PlayerVerbs.walk_to(ctx, "", "door", 100.0)["legs"], 1)
        ctx.follow_run.assert_not_called()

    def test_talk_follows_an_npc_that_walked_out_of_reach_before_the_press(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x1348C
        ctx.my_position.return_value = [0.0, 0.0, -60.0]  # a bank below him: 3D reach
        ctx.place_of.side_effect = lambda *a: (  # in reach at the press, walked on after it, caught up
            [80.0, 0.0, 0.0] if ctx.walk_to.called else [176.0, 0.0, 0.0] if ctx.activate_ref.called else [120.0, 0.0, 0.0])
        ctx.talking_to.side_effect = lambda *a: ctx.activate_ref.call_count >= 2
        ctx.wait_for.side_effect = polls(1)
        ctx.dialogue.return_value = {"options": [{"text": "What's your problem with Sven?"}]}
        PlayerVerbs.talk_to(ctx, "", "faendal")
        self.assertEqual(ctx.activate_ref.call_count, 2)  # pressed, found him walked off, closer, pressed again
        ctx.walk_to.assert_called_once_with("", "faendal", 80.0)

    def test_walk_to_a_target_already_in_reach_moves_nobody(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x5000
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [10.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_probe.return_value = {"crossing": {"route": [[0, 0, 0]], "to": [300, 0, 0], "gap": 300.0}}
        self.assertEqual(PlayerVerbs.walk_to(ctx, "", "door", 100.0)["crossings"], 0)
        ctx.cross.assert_not_called()
        ctx.path_leg.assert_not_called()

    def test_walk_to_crosses_a_cut_navmesh_by_input_then_paths_on(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.resolve.return_value = 0x5000
        ctx.my_position.side_effect = lambda instance: (
            [950.0, 0.0, 0.0] if ctx.path_leg.called else [600.0, 0.0, 0.0] if ctx.cross.called else [0.0, 0.0, 0.0])
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.is_actor.return_value = False
        ctx.path_leg.return_value = "arrived"
        crossing = {"route": [[0, 0, 0]], "to": [300, 0, 0], "gap": 300.0}
        ctx.path_probe.side_effect = lambda *args: {} if ctx.cross.called else {"crossing": crossing}
        walked = PlayerVerbs.walk_to(ctx, "", "door", 100.0, straight=False)
        self.assertEqual((walked["pathed"], walked["crossings"]), (True, 1))
        ctx.path_leg.assert_called()  # on by path once across
        ctx.cross.assert_called_once_with("", crossing)

    def test_a_path_the_engine_ends_at_once_is_refused(self):
        from coop_harness.actions.play_verbs import PlayerVerbs
        ctx = Mock()
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [650.0, 0.0, 0.0]
        ctx.player_command.side_effect = lambda instance, request: (
            {"ok": True, "id": 5} if request["cmd"] == "papyrus_call" else {"ok": True, "done": True, "value": False})
        self.assertEqual(PlayerVerbs.path_leg(ctx, "", 0x837, 150.0, time.monotonic() + 10), "refused")

    def test_a_walk_fails_in_seconds_not_minutes(self):
        from coop_harness.actions.play_verbs import travel_seconds, RUN_SPEED
        self.assertAlmostEqual(travel_seconds(2500, 250), 30.0)
        self.assertLess(travel_seconds(1000), 20.0)  # running: 1000 units take ~3 s
        self.assertEqual(travel_seconds(0), 10.0)
        self.assertGreater(RUN_SPEED, 300)

    def test_a_run_that_stops_moving_has_stalled(self):
        from coop_harness.actions.play_verbs import stalled
        moving = [(t / 10, [35.0 * t, 0.0, 0.0]) for t in range(30)]
        self.assertFalse(stalled(moving, 2.9))
        stuck = moving[:10] + [(t / 10, [315.0 + t * 0.5, 0.0, 0.0]) for t in range(10, 30)]
        self.assertTrue(stalled(stuck, 2.9))
        self.assertFalse(stalled(stuck[:5], 0.4))  # not under way long enough to tell

    def clock(self, module):
        """A controlled clock in that module's `time`: time.sleep moves it on."""
        now = [0.0]
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch.object(module.time, "monotonic", lambda: now[0]))
        stack.enter_context(patch.object(module.time, "sleep", lambda seconds: now.__setitem__(0, now[0] + seconds)))
        return now

    def test_a_run_by_input_waits_out_its_ready_conditions(self):
        from coop_harness.actions import play_verbs as verbs
        now = self.clock(verbs)
        ctx = Mock()
        ctx.my_position.return_value = [0.0, 0.0, 0.0]
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        ctx.act_start.return_value = 1
        ctx.player_command.side_effect = lambda instance, request: {"id": 1, "phase": "ready" if now[0] < 3 else "ended",
                                                                    "outcome": {"status": "done"}}
        self.assertTrue(verbs.PlayerVerbs.run_straight(ctx, "", 0x837, 100.0))

    def test_a_long_walk_to_an_object_gets_a_walk_s_time(self):
        from coop_harness.actions import play_verbs as verbs
        now = self.clock(verbs)
        ctx = Mock()
        ctx.path_probe.return_value = {}
        ctx.resolve.return_value = 0x837
        ctx.is_actor.return_value = False
        ctx.my_position.side_effect = lambda instance: [now[0] * 80.0, 0.0, 0.0]
        ctx.place_of.return_value = [10000.0, 0.0, 0.0]
        def leg(*args):
            now[0] += 4.0
            return "done"
        ctx.path_leg.side_effect = leg
        self.assertTrue(verbs.PlayerVerbs.walk_to(ctx, "", "door", 100.0)["pathed"])

    def test_a_walk_round_a_river_gets_the_engine_path_s_time(self):
        from coop_harness.actions import play_verbs as verbs
        now = self.clock(verbs)
        ctx = Mock()
        ctx.resolve.return_value = 0x1341F
        ctx.is_actor.return_value = False
        ctx.path_probe.return_value = {"built": True, "path_length": 6000}  # 1000 straight, 6000 by the bridge
        ctx.my_position.side_effect = lambda instance: [min(1000.0, max(0.0, now[0] - 60.0) * 80.0), 0.0, 0.0]
        ctx.place_of.return_value = [1000.0, 0.0, 0.0]
        def leg(*args):
            now[0] += 4.0
            return "done"
        ctx.path_leg.side_effect = leg
        self.assertTrue(verbs.PlayerVerbs.walk_to(ctx, "", "door", 100.0)["pathed"])  # 72 s along: within 6000's time

    def test_a_run_gets_its_time_to_set_off_before_standing_still_counts(self):
        from coop_harness.actions.play_verbs import set_off
        self.assertFalse(set_off([0, 0, 0], [0, 0, 0], 2.0))  # the engine has not started it yet
        self.assertTrue(set_off([0, 0, 0], [50, 0, 0], 2.0))
        self.assertTrue(set_off([0, 0, 0], [0, 0, 0], 6.0))

    def test_always_run_is_switched_on_for_a_walk_and_back_after(self):
        from coop_harness.actions.play_verbs import always_running
        ctx = Mock()
        states = iter([{"always_run": False}, {"always_run": True}])
        ctx.local_player.side_effect = lambda instance: next(states)
        ctx.wait_for.side_effect = polls(1)
        with always_running(ctx, "client"):
            self.assertEqual(ctx.toggle_always_run.call_count, 1)
        self.assertEqual(ctx.toggle_always_run.call_count, 2)
        ctx.reset_mock()
        ctx.local_player.side_effect = None
        ctx.local_player.return_value = {"always_run": True}
        with always_running(ctx, ""):
            pass
        ctx.toggle_always_run.assert_not_called()

    def test_handles_resolve_per_game(self):
        session = Session()
        self.addCleanup(session.close)
        session.name_handle("lydia", {"host": 0x812, "guest": 0x833})
        self.assertEqual(session.resolve("lydia", "host"), 0x812)
        self.assertEqual(session.resolve("lydia", "client"), 0x833)
        self.assertEqual(session.resolve("player", "guest"), 0x14)
        with self.assertRaises(Inconclusive):
            session.resolve("nobody", "host")
