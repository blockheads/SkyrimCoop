"""Clips, kill moves and animation graphs read from recorded traces."""
import unittest
from unittest.mock import MagicMock, Mock, patch

from coop_harness import Session
from coop_harness.actions.actors import ActorsActions
from coop_harness.actions.combat import CombatActions
from coop_harness.actions.physics import PhysicsActions
from coop_harness.common import ROOT
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.checks import combat, dialogue
from coop_harness.offline import Failed, polls


class ClipLoads(unittest.TestCase):
    def setUp(self):
        self.ctx = MagicMock()
        self.ctx.CLIP_LOADS_HELD = set()
        self.ctx.failure = Failed

    def test_clip_release_precedes_cleanup_that_can_fail(self):
        from coop_harness.actions.repro import ReproActions
        self.ctx.CLIP_LOADS_HELD = {"client"}
        self.ctx.voice_unwatch.side_effect = TestFailure("observer unavailable")
        with self.assertRaisesRegex(TestFailure, "observer unavailable"):
            ReproActions.unstage(self.ctx)
        self.ctx.hold_clip_loads.assert_called_once_with("client", False)

    def test_missed_replies_leave_the_hold_for_unstage(self):
        from coop_harness.actions.repro import ReproActions
        self.ctx.player_command.side_effect = [TestFailure("timeout"), {"held": True}, {"held": False}]
        with self.assertRaisesRegex(TestFailure, "timeout"):
            ActorsActions.hold_clip_loads(self.ctx, "client")
        with self.assertRaisesRegex(Failed, "did not confirm"):
            ActorsActions.hold_clip_loads(self.ctx, "client", False)
        self.assertEqual(self.ctx.CLIP_LOADS_HELD, {"client"})
        self.ctx.hold_clip_loads.side_effect = lambda *args: ActorsActions.hold_clip_loads(self.ctx, *args)
        self.ctx.staged.return_value = []
        self.ctx.LINE_DELAY = 40
        ReproActions.unstage(self.ctx)
        self.assertFalse(self.ctx.CLIP_LOADS_HELD)
        self.assertEqual(self.ctx.LINE_DELAY, 0)
        ReproActions.unstage(self.ctx)
        self.ctx.hold_clip_loads.assert_called_once_with("client", False)
        self.ctx.line_delay.assert_called_once_with(0)
        self.assertEqual([sent.args for sent in self.ctx.player_command.call_args_list], [
            ("client", {"cmd": "clip_loads", "hold": held}) for held in (True, False, False)
        ])

    def test_town_idles_wait_for_the_copies_to_catch_up_and_fail_on_a_lasting_difference(self):
        from coop_harness.actions import clip_loads
        for lasting in (False, True):
            with self.subTest(lasting=lasting):
                ctx = Session()
                self.addCleanup(ctx.close)
                ctx.check_for_crash = Mock()
                ctx.expect_instant_callbacks_held = Mock()
                hod = "Hod state.sit_sleep: host (owner) 3 vs client copy 0"
                ctx.check_desync = Mock(side_effect=lambda known: [hod] if lasting or ctx.check_desync.call_count < 3 else [])
                with patch.object(clip_loads, "CATCH_UP_SECONDS", 0.5):
                    if lasting:
                        with self.assertRaisesRegex(TestFailure, "copies catch up with their owners.*Hod"):
                            clip_loads.HeldClips(ctx).expect_idles_load(seconds=45)
                    else:
                        clip_loads.HeldClips(ctx).expect_idles_load(seconds=45)
                        self.assertEqual(ctx.check_desync.call_count, 3)
                ctx.expect_instant_callbacks_held.assert_called_once_with("client", seconds=45)

    def test_clip_scenarios_try_to_release_on_failure_and_keep_an_unconfirmed_release_for_retry(self):
        for name, observation in (("copy_deleted_while_clips_load", "copy_goes_while_turn_loads"),
                                  ("instant_clip_load_replaced", "expect_instant_callbacks_held")):
            with self.subTest(scenario=name):
                ctx = Session()
                self.addCleanup(ctx.close)
                ctx.scene = Mock()
                ctx.freeze_world = Mock()
                ctx.player_command = Mock(side_effect=[{"held": True}, TestFailure("lost release"), {"held": False}])
                setattr(ctx, observation, Mock(side_effect=TestFailure("observation failed")))
                with self.assertRaisesRegex(TestFailure, "observation failed"):
                    ctx.registry.launches[name].run(ctx)  # the second is a round of the first
                self.assertEqual([sent.args for sent in ctx.player_command.call_args_list], [
                    ("client", {"cmd": "clip_loads", "hold": True}),
                    ("client", {"cmd": "clip_loads", "hold": False}),
                ])
                self.assertEqual(ctx.CLIP_LOADS_HELD, {"client"})
                ctx.unstage()
                self.assertEqual(ctx.player_command.call_count, 3)
                ctx.player_command.assert_called_with("client", {"cmd": "clip_loads", "hold": False})
                self.assertFalse(ctx.CLIP_LOADS_HELD)

    def test_deletion_must_keep_the_same_copy_reader(self):
        ctx = self.ctx
        ctx.spawn_host_npc.return_value = (15, 3, 42)
        ctx.graph_stream.return_value = {"actors": [{"form": 15, "role": "owner"}]}
        ctx.host_npc_state.return_value = ctx.local_player.return_value = {"position": [1, 2, 3]}
        ctx.game.return_value.rpc.side_effect = [None, {"ok": True, "deleted": True, "has_3d": False}]
        ctx.wait_for.side_effect = polls(2)
        turn = dict(live=True, kind=47, copy=42, reader=7, owner_gone=False, callback_held=True)
        other = dict(turn, copy=43, reader=8)
        ctx.queued_clip_loads.side_effect = [[dict(turn, reader=1)], [], [other], [other, turn], [other, dict(turn, reader=9)]]
        with self.assertRaisesRegex(Failed, "lost its queued turn reader"):
            ActorsActions.copy_goes_while_turn_loads(ctx)
        ctx.remove_host_npc.assert_called_once_with(15)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)
        self.assertEqual([call.args for call in ctx.hold_clip_loads.call_args_list], [("client", False), ("client",)])

    def test_instant_loads_need_proof_of_the_callback(self):
        for held, error, message in ((False, Failed, "lost a queued"), (None, Inconclusive, "could not identify")):
            self.ctx.queued_clip_loads.return_value = [dict(live=True, kind=4, owner=7, callback_held=held)]
            with self.assertRaisesRegex(error, message):
                ActorsActions.expect_instant_callbacks_held(self.ctx, "client")

    def test_only_private_readers_count_and_release_waits_for_the_queue(self):
        ctx = self.ctx
        ambient = dict(live=True, kind=4, owner=21, callback_held=True)
        first = dict(ambient, owner=0, copy=30, reader=7)
        second = dict(first, reader=8)
        ctx.queued_clip_loads.side_effect = [[ambient, first], [first, second], [second], []]
        ctx.game_frame.side_effect = [0, 15, 30, 45]
        ctx.wait_for.side_effect = polls(2)
        result = ActorsActions.expect_instant_callbacks_held(ctx, "client", seconds=0)
        self.assertEqual(result, {"instant_loads": 2})
        self.assertEqual(ctx.queued_clip_loads.call_count, 4)
        ctx.hold_clip_loads.assert_called_once_with(instance="client", held=False)


class WhoWakes(unittest.TestCase):
    def watch(self, poll_fails=False, stop_fails=False):
        ctx = MagicMock()
        ctx.resolve.side_effect = lambda ref, instance: ref
        def command(instance, request):
            if request.get("stop") and stop_fails:
                raise TestFailure("stop refused")
            if "refs" not in request and not request.get("stop") and poll_fails:
                raise TestFailure("poll timed out")
            return {"events": [], "dropped": 0, "disabled_hooks": ""}
        ctx.player_command.side_effect = command
        return ctx

    def stops(self, ctx):
        return [call.args[1] for call in ctx.player_command.call_args_list if call.args[1].get("stop")]

    def test_frame_observations_do_not_claim_zero_native_calls(self):
        ctx = self.watch()
        ctx.player_command.side_effect = [
            {"events": [], "callers_available": False},
            {"events": [{"ref": 42, "what": "woke"}, {"ref": 42, "what": "slept"}]},
        ]
        result = PhysicsActions.who_wakes(ctx, "", [42], seconds=0)
        self.assertEqual(result["woke"], {"2A": 1})
        self.assertEqual(result["slept"], {"2A": 1})
        for field in ("calls", "callers", "through"):
            self.assertIsNone(result[field])
        self.assertIn("60849", result["callers_error"])
        self.assertIn("61525", result["callers_error"])

    def test_an_idle_native_watch_can_report_zero_calls(self):
        ctx = self.watch()
        ctx.player_command.side_effect = [{"events": [], "callers_available": True}, {"events": []}]
        result = PhysicsActions.who_wakes(ctx, "", [42], seconds=0)
        self.assertEqual((result["calls"], result["callers"], result["through"]), (0, [], {}))
        self.assertNotIn("callers_error", result)

    def test_native_watch_keeps_stacks_and_the_triggering_body_across_drains(self):
        ctx = self.watch()
        activate = {"ref": 42, "what": "activate", "stack": ["a"]}
        island = {"ref": 42, "what": "mark_island", "stack": ["b", "a"],
                  "through": {"ref": 20, "base": 12, "motion": 4}}
        ctx.player_command.side_effect = [
            {"events": [activate], "dropped": 2, "callers_available": True, "disabled_hooks": "one,two"},
            {"events": [island, {"ref": 42, "what": "woke"}], "dropped": 3},
            {"events": [activate, {"ref": 42, "what": "slept"}], "dropped": 1},
        ]
        with patch("coop_harness.actions.physics.time.monotonic", side_effect=[0, 0, 1]), \
             patch("coop_harness.actions.physics.time.sleep"):
            result = PhysicsActions.who_wakes(ctx, "", [42], seconds=1)
        self.assertEqual([call.args for call in ctx.player_command.call_args_list], [
            ("", {"cmd": "activate_watch", "refs": [42]}),
            ("", {"cmd": "activate_watch"}),
            ("", {"cmd": "activate_watch", "stop": True}),
        ])
        self.assertEqual(result["calls"], 3)
        self.assertEqual(result["woke"], {"2A": 1})
        self.assertEqual(result["slept"], {"2A": 1})
        self.assertEqual(result["through"], {"14 (base C, motion 4)": 1})
        self.assertEqual(result["callers"], [
            {"what": "activate", "count": 2, "stack": "a"},
            {"what": "mark_island", "count": 1, "stack": "b < a"},
        ])
        self.assertEqual(result["dropped"], 6)
        self.assertEqual(result["hooks_left_out"], 2)

    def test_a_missed_start_reply_still_stops_the_watch(self):
        ctx = self.watch()
        ctx.player_command.side_effect = [TestFailure("start timed out"), TestFailure("stop refused")]
        with self.assertRaisesRegex(TestFailure, "start timed out"):
            PhysicsActions.who_wakes(ctx, "", [42], seconds=0)
        self.assertEqual(len(self.stops(ctx)), 1)

    def test_a_failed_poll_still_stops_the_watch_and_keeps_its_error(self):
        ctx = self.watch(poll_fails=True)
        with patch("coop_harness.actions.physics.time.sleep"), self.assertRaisesRegex(TestFailure, "poll timed out"):
            PhysicsActions.who_wakes(ctx, "", [0x33288], seconds=5)
        self.assertEqual(len(self.stops(ctx)), 1)

    def test_a_failed_stop_never_hides_the_first_error(self):
        ctx = self.watch(poll_fails=True, stop_fails=True)
        with patch("coop_harness.actions.physics.time.sleep"), self.assertRaisesRegex(TestFailure, "poll timed out"):
            PhysicsActions.who_wakes(ctx, "", [0x33288], seconds=5)

    def test_a_failed_stop_after_a_clean_watch_is_reported(self):
        ctx = self.watch(stop_fails=True)
        with patch("coop_harness.actions.physics.time.sleep"), self.assertRaisesRegex(TestFailure, "stop refused"):
            PhysicsActions.who_wakes(ctx, "", [0x33288], seconds=0)


class KillMoveActions(unittest.TestCase):
    def test_bare_hands_clear_a_spell_and_a_weapon_from_their_own_hands(self):
        ctx = MagicMock()
        hands = [{"state": {"hands": [0x12FCD, 0x12EB7]}}, {"state": {"hands": [0, 0]}}]
        ctx.player_snapshot.side_effect = lambda instance: hands.pop(0) if len(hands) > 1 else hands[0]
        ctx.game.return_value.rpc.return_value = {"ok": True}
        CombatActions.equip_weapon(ctx, "", 0)
        ctx.game.return_value.rpc.assert_called_once_with({"cmd": "lower_hands"})
        predicate = ctx.wait_for.call_args.args[1]
        self.assertTrue(predicate())
        hands[0] = {"state": {}}
        self.assertFalse(predicate())

    def test_bare_hands_need_a_hands_readout(self):
        ctx = MagicMock()
        ctx.player_snapshot.return_value = {}
        ctx.failure = Failed
        with self.assertRaises(Inconclusive):
            CombatActions.equip_weapon(ctx, "", 0)
        ctx.game.return_value.rpc.assert_not_called()


class KillMoveTableTests(unittest.TestCase):
    """The kill move table and the measures kill_move_on takes per kill move (docs/re/systems/kill-moves.md)."""

    @staticmethod
    def trace(offsets, blow="KillActor"):
        """Two games' pairs: each game's attacker at the origin, the victim at `offsets[game]` (gap, height) from it,
        from that game's own kill move start, its `blow` event at 1.5 s; the client's clip starts 0.3 s later (a copy's lag)."""
        from coop_harness.objects import AnimTrace
        trace = AnimTrace.__new__(AnimTrace)
        trace.entries, trace.session = [], MagicMock()
        for game, start in (("", 10.0), ("client", 10.3)):
            trace.entries.append({"game": game, "who": "attacker", "kind": "state", "time": start, "state": {"kill_move": True}})
            for step in range(20):
                t = start + step * 0.1
                gap, height = offsets[game](step * 0.1)
                trace.entries.append({"game": game, "who": "attacker", "kind": "pos", "time": t, "pos": [0, 0, 0], "yaw": 0.0})
                trace.entries.append({"game": game, "who": "victim", "kind": "pos", "time": t, "pos": [0, gap, height], "yaw": 3.14})
            trace.entries.append({"game": game, "who": "victim", "kind": "graph", "event": blow, "time": start + 1.5})
        return trace

    def test_a_copy_behind_its_owner_by_its_lag_shows_the_pair_alike(self):
        from coop_harness.actions.combat import kill_move_apart
        same = lambda t: (60.0, 0.0)
        apart = kill_move_apart(self.trace({"": same, "client": same}), "", "client")
        self.assertEqual((apart["gap"], apart["height"], apart["turn"]), (0.0, 0.0, 0.0))

    def test_a_victim_shown_higher_on_the_other_game_is_measured_before_the_blow_only(self):
        from coop_harness.actions.combat import kill_move_apart
        # Above by 30 until the blow (1.5 s), by 90 after it: the ragdoll's fall is not the pair's.
        higher = lambda t: (60.0, 30.0 if t < 1.55 else 90.0)
        apart = kill_move_apart(self.trace({"": lambda t: (60.0, 0.0), "client": higher}), "", "client")
        self.assertEqual(apart["height"], 30.0)

    def test_a_clip_without_killactor_is_measured_to_its_killmoveend(self):
        from coop_harness.actions.combat import kill_move_apart
        # Vanilla pa_KillMove2HMSlash: no KillActor, the kill at KillMoveEnd (kill-moves.md); its fall is not the pair's.
        higher = lambda t: (60.0, 0.0 if t < 1.55 else 50.0)
        apart = kill_move_apart(self.trace({"": lambda t: (60.0, 0.0), "client": higher}, blow="KillMoveEnd"), "", "client")
        self.assertEqual(apart["height"], 0.0)

    def test_the_table_has_each_weapons_kill_moves_on_a_person(self):
        from coop_harness.actions.combat import KILL_MOVE_TABLE, KILL_MOVE_WEAPONS
        rows = {(row["victim"], row["weapon"], row["behind"], bool(row["perks"])): row["events"] for row in KILL_MOVE_TABLE}
        self.assertIn("pa_KillMove2HWChopKick", rows[("bandit", "battleaxe", False, False)])
        self.assertEqual(rows[("bandit", "sword", True, False)], ["pa_KillMove1HMBackStab"])
        self.assertIn("pa_KillMove2HWDraugrA", rows[("draugr", "battleaxe", False, False)])
        self.assertNotIn(("bandit", "mace", True, False), rows)  # pa_KillingBlow: no kill move (kill-moves.md)
        self.assertTrue(all(row["weapon"] in KILL_MOVE_WEAPONS or row["weapon"] == "dual swords" for row in KILL_MOVE_TABLE))


class LevelWithVictimTests(unittest.TestCase):
    """20261218-092042: every sabre cat swing left from on the cat's head, the kill move roots' GetTargetHeight refused."""

    def test_a_player_on_the_cats_head_is_not_level(self):
        for height in (-59.0, -88.0, -38.0):
            self.assertEqual(combat.level_with_victim(height), [f"the attacker stands {abs(height):.0f} above its victim, outside 35"])

    def test_level_paired_swings_pass(self):
        for height in (0.0, -0.4, 1.0, 35.0, -35.0):
            self.assertEqual(combat.level_with_victim(height), [])

    def test_an_unread_height_is_named(self):
        self.assertEqual(combat.level_with_victim(None), ["no height read"])


class AttackTakenTests(unittest.TestCase):
    """kill-moves-every 20261218-092042, swing 093907: a press refused while landing, the held press taken 2.1 s later."""

    def test_the_window_opens_at_the_swing_the_game_took(self):
        from coop_harness.checks.combat import attack_taken
        entry = lambda t, event, taken, who="attacker", game="client": {
            "game": game, "who": who, "kind": "input", "event": event, "taken": taken, "time": t}
        entries = [entry(47.909, "attackPowerStartInPlace", False), entry(47.94, "JumpLand", True),
                   entry(48.0, "attackStart", True, who="victim"), entry(48.1, "attackStart", True, game=""),
                   entry(50.047, "attackPowerStartInPlace", True), entry(50.673, "pa_KillMoveSabreCatShortA", True)]
        self.assertEqual(attack_taken(entries, "client")["time"], 50.047)
        self.assertIsNone(attack_taken(entries[:4], "client"))

    def test_a_kill_move_picked_at_the_swing_is_its_own_taken_swing(self):
        from coop_harness.checks.combat import attack_taken
        entries = [{"game": "", "who": "attacker", "kind": "input", "event": "pa_KillMoveBearA", "taken": True, "time": 1.0}]
        self.assertEqual(attack_taken(entries, "")["event"], "pa_KillMoveBearA")


class SkippedClipTests(unittest.TestCase):
    def trace(self, *states):
        return [{"kind": "clips", "game": "client", "who": "lucan", "detail": {name: state}} for name, state in states]

    def test_a_clip_that_ends_without_its_file_is_named(self):
        trace = self.trace(("Enter", {"loaded": False, "at_end": False}), ("Enter", {"loaded": False, "at_end": True}),
                           ("Idle", {"loaded": True, "at_end": False}))
        self.assertEqual(dialogue.skipped_clips(trace), ["[client] lucan: Enter"])

    def test_a_clip_whose_file_arrives_in_time_is_not(self):
        trace = self.trace(("Enter", {"loaded": False, "at_end": False}), ("Enter", {"loaded": True, "at_end": True}))
        self.assertEqual(dialogue.skipped_clips(trace), [])


class ClipMismatchTests(unittest.TestCase):
    def trace(self, *rows):
        return [{"kind": "clips", "game": game, "who": "lucan", "time": at, "clips": list(clips),
                                         "detail": {c: {"local_time": t, "duration": 3.0} for c, t in clips.items()}}
                                        for at, game, clips in rows]

    def test_only_observed_idle_and_gesture_starts_count(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (2.0, "", {"IdleHDLeftAngry": 0.0}),
                           (3.0, "", {"DialogueNeutral": 0.0}))
        trace[1:1] = [dict(kind="action", game="", who="lucan", event=event, time=1.0)
                      for event in ("IdleStopInstant", "moveStart", "IdleHDLeftAngry")]
        self.assertEqual(dialogue.clip_starts(trace, "", "lucan"), [(2.0, "IdleHDLeftAngry"), (3.0, "DialogueNeutral")])

    def test_the_same_clip_a_moment_later_matches(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (0.1, "client", {"Idle": 1.0}), (5.0, "", {"Arms": 0.0}),
                           (5.3, "client", {"Arms": 0.0}), (9.0, "", {"Idle": 1.5}), (9.0, "client", {"Idle": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace), ([], 0))

    def test_an_action_playing_another_clip_is_named_on_both_sides(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (0.0, "client", {"Idle": 1.0}), (2.0, "", {"NPC_TurnLeft180": 0.0}),
                           (2.2, "client", {"NPC_TurnLeft90": 0.0}), (9.0, "", {"Idle": 1.5}), (9.0, "client", {"Idle": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace)[0], ["lucan host NPC_TurnLeft180 at 2.0s", "lucan guest NPC_TurnLeft90 at 2.2s"])

    def test_the_counter_loop_running_on_its_own_clock_is_named(self):
        arms = "AnimObjectCounterRightToArm"
        trace = self.trace((0.0, "", {"Loop": 1.0}), (0.0, "client", {"Loop": 1.0}), (7.3, "client", {arms: 0.0}),
                           (26.7, "", {arms: 0.0}), (40.0, "", {"Loop": 1.5}), (40.0, "client", {"Loop": 1.5}))
        self.assertEqual(sorted(dialogue.clip_mismatches(trace)[0]), [f"lucan guest {arms} at 7.3s", f"lucan host {arms} at 26.7s"])

    def test_a_final_gesture_is_compared_once_watched_past_it(self):
        rows = [(0.0, "", {"Idle": 1.0}), (0.1, "client", {"Idle": 1.0}), (2.0, "", {"ExpressiveE": 0.0}), (2.3, "client", {"ExpressiveH": 0.0})]
        trace = self.trace(*rows)
        self.assertEqual(dialogue.clip_mismatches(trace)[0], [])
        for game in ("", "client"):  # places, each frame, no clip changing
            trace.append({"kind": "pos", "game": game, "who": "lucan", "time": 5.0})
        self.assertEqual(dialogue.clip_mismatches(trace)[0], ["lucan host ExpressiveE at 1.9s", "lucan guest ExpressiveH at 2.2s"])

    def test_a_trace_stopped_before_its_last_clip_is_compared_fails(self):
        from coop_harness.checks.counter import watched_through
        entries = self.trace((0.0, "", {"Idle": 1.0}), (0.1, "client", {"Idle": 1.0}))
        row = dict(games=["", "client"], entries=entries)
        self.assertEqual(len(watched_through(row, 3.0)), 2)
        for game in row["games"]:
            entries.append(dict(kind="pos", game=game, time=3.0))
        self.assertFalse(watched_through(row, 3.0))

    def test_clips_before_since_are_not_compared(self):
        trace = self.trace((0.0, "", {"Loop": 1.0}), (0.0, "client", {"Loop": 1.0}), (2.0, "client", {"Loop": 1.2, "Early": 0.0}),
                           (9.0, "", {"Loop": 1.5}), (9.0, "client", {"Loop": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace, since=5.0), ([], 0))

    def test_blended_clips_are_counted_not_compared(self):
        trace = self.trace((0.0, "", {"Idle": 1.0}), (0.0, "client", {"Idle": 1.0}), (2.0, "", {"Idle": 1.5, "MT_WalkForwardLeft": 0.0}),
                           (9.0, "", {"Idle": 1.5}), (9.0, "client", {"Idle": 1.5}))
        self.assertEqual(dialogue.clip_mismatches(trace), ([], 1))

    def test_a_clip_cut_short_and_begun_again_is_a_start_a_loop_is_not(self):
        trace = self.trace((0.0, "", {"Turn": 1.0, "Idle": 2.9}), (0.5, "", {"Turn": 0.02, "Idle": 0.4}))
        self.assertEqual(dialogue.clip_starts(trace, "", "lucan"), [(0.5, "Turn")])

    def test_a_restart_between_samples_shows_in_its_start_time(self):
        # Skyrim: 0.02 at both samples, 0.58 s apart: the host's MT_IdleHHDRightEnter begun again by a moveStop.
        trace = self.trace((11.24, "", {"Enter": 0.02}), (11.82, "", {"Enter": 0.02}))
        self.assertEqual(dialogue.clip_starts(trace, "", "lucan"), [(11.82, "Enter")])


class GraphApartTests(unittest.TestCase):
    """The live comparison (comparisons.GraphApart): only what stays apart from the owner's state now counts."""

    @staticmethod
    def apart():
        from coop_harness.comparisons import GraphApart
        return GraphApart(lasting=2.0)

    def test_an_owner_that_moved_on_is_read_where_it_is_now(self):
        # Skyrim, 2026-11-06: the action's snapshot said 44 s apart; live, the two agree once the transition ends.
        apart = self.apart()
        apart.observe(1, {"Idle", "Leaving"}, {"Idle"}, 10.0)
        apart.observe(1, {"Idle"}, {"Idle"}, 10.3)
        self.assertEqual(apart.finish(60.0), [])
        self.assertEqual(apart.samples, 2)

    def test_a_copy_really_apart_counts_once_with_its_sides(self):
        # Sigrid 13483: the owner dropped the idle, her copy plays it.
        apart = self.apart()
        for now in (10.0, 11.0, 12.0, 13.9):
            apart.observe(2, {"Default"}, {"Default", "IdlePickup_Ground"}, now)
        apart.observe(2, {"Default"}, {"Default"}, 14.0)
        self.assertEqual(apart.finish(20.0), [{"actor": 2, "at": 10.0, "seconds": 4.0, "owner_only": [], "copy_only": ["IdlePickup_Ground"]}])

    def test_a_copy_following_a_moment_late_does_not_count(self):
        apart = self.apart()
        apart.observe(3, {"Walk"}, {"Idle"}, 10.0)
        apart.observe(3, {"Walk"}, {"Walk"}, 11.9)
        self.assertEqual(apart.finish(20.0), [])

    def test_a_graph_not_read_is_no_evidence(self):
        apart = self.apart()
        apart.observe(4, {"Walk"}, {"Idle"}, 10.0)
        apart.observe(4, None, {"Idle"}, 11.0)
        apart.observe(4, {"Walk"}, {"Idle"}, 12.0)
        self.assertEqual(apart.finish(12.5), [])
        self.assertEqual(apart.samples, 2)

    def test_still_apart_at_the_end_counts(self):
        apart = self.apart()
        apart.observe(5, {"Walk"}, {"Idle"}, 10.0)
        self.assertEqual(apart.finish(13.0)[0]["seconds"], 3.0)

    def test_an_actor_no_longer_read_is_no_evidence(self):
        # Skyrim: the party leaves Riverwood, and the graphs left behind stand still where each game last had them.
        apart = self.apart()
        apart.observe(6, {"Walk"}, {"Idle"}, 10.0)
        apart.observe(7, {"Walk"}, {"Idle"}, 10.0)
        apart.keep_only([7])
        self.assertEqual([run["actor"] for run in apart.finish(13.0)], [7])

    def test_a_long_run_no_longer_read_stands_at_its_last_reading(self):
        apart = self.apart()
        for now in (10.0, 13.0, 16.0):
            apart.observe(8, {"Walk"}, {"Idle"}, now)
        apart.observe(8, None, {"Idle"}, 17.0)
        for now in (20.0, 26.0):
            apart.observe(9, {"Walk"}, {"Idle"}, now)
        apart.keep_only([])
        runs = apart.finish(99.0)
        self.assertEqual([(run["actor"], run["seconds"], run["lost"]) for run in runs], [(8, 6.0, True), (9, 6.0, True)])
        from coop_harness.comparisons import graph_apart_line
        self.assertIn("until no longer read", graph_apart_line(apart, 0.0))

    def test_a_graph_that_stopped_cannot_make_a_run(self):
        # An NPC dies just after the pairs were read: its graph stands still and is read for up to 3 s more.
        apart = self.apart()
        for now in (10.0, 12.0, 13.0):
            apart.observe(1, {"Walk"}, {"Idle"}, now)
        apart.keep_only([])
        self.assertEqual(apart.finish(99.0), [])

    def test_a_newly_loaded_npc_never_takes_a_watched_ones_place(self):
        from coop_harness.comparisons import choose_pairs
        pair = lambda owner: (owner, owner + 100)
        self.assertEqual(choose_pairs([pair(5), pair(6)], (), 1, set()), {5})
        # 1 now sorts first, 5 is still read.
        self.assertEqual(choose_pairs([pair(1), pair(5)], (), 1, {5}), {5})
        # 5 has gone: the place is free.
        self.assertEqual(choose_pairs([pair(1)], (), 1, {5}), {1})
        self.assertEqual(choose_pairs([pair(1), pair(5)], {5}, None, set()), {5})
        self.assertEqual(choose_pairs([pair(1), pair(5)], (), None, set()), {1, 5})

    def test_held_copies_are_not_paired_by_their_empty_session(self):
        from coop_harness.observations import Observations
        ctx = Observations()
        row = lambda role, sid: {"role": role, "player": False, "mod": {"session_id": sid},
                                 "placement": {"has_3d": True}, "state": {"dead": False}}
        class Game:
            def __init__(self, world):
                self.world = world
            def read_status(self):
                return {"world": self.world}
        # A guest's held copy and an unlinked own NPC both read -1, as a real pair (1) goes on.
        host = {"1": row("own", 1), "2": row("own", -1)}
        guest = {"11": row("copy", 1), "12": row("copy", -1)}
        self.assertEqual(ctx.copy_pairs([Game(host), Game(guest)]), {1: (1, 11)})

    def test_only_a_living_npc_in_3d_is_watched(self):
        from coop_harness.observations import Observations
        ctx = Observations()
        row = lambda role, sid, **more: {"role": role, "player": more.pop("player", False), "mod": {"session_id": sid},
                                         "placement": {"has_3d": more.pop("has_3d", True)}, "state": {"dead": more.pop("dead", False)}}
        class Game:
            def __init__(self, world):
                self.world = world
            def read_status(self):
                return {"world": self.world}
        host = {"1": row("own", 1), "2": row("own", 2, dead=True), "3": row("own", 3), "4": row("own", 4, player=True), "5": row("own", 5)}
        guest = {"11": row("copy", 1), "12": row("copy", 2, dead=True), "13": row("copy", 3, has_3d=False), "14": row("copy", 4, player=True)}
        self.assertEqual(ctx.copy_pairs([Game(host), Game(guest)]), {1: (1, 11)})

    def test_the_flow_line_says_what_it_read(self):
        from coop_harness.comparisons import graph_apart_line
        self.assertEqual(graph_apart_line(self.apart(), 0.0), "")
        apart = self.apart()
        apart.observe(0x13483, {"A"}, {"A"}, 1.0)
        self.assertIn("no run of 2 s", graph_apart_line(apart, 0.0))


class ActiveStatesTests(unittest.TestCase):
    """graph_state's reply: an empty graph is a reading, no reply or broken bytes are none."""

    @staticmethod
    def saved(machines=(("m", "s"),), header=8):
        text = lambda value: len(value).to_bytes(2, "little") + value.encode()
        section = len(machines).to_bytes(4, "little")
        for machine, state in machines:
            section += text(machine) + bytes(4) + text(state) + bytes(8)
        return (bytes(header) + text("p") + len(section).to_bytes(4, "little") + section).hex()

    def test_a_graph_reads_as_its_states(self):
        from coop_harness.comparisons import active_states
        self.assertEqual(active_states(self.saved()), {"p/m=s"})
        self.assertEqual(active_states(self.saved(())), set())
        # Non-actor references omit the 8-byte actor flags prefix.
        self.assertEqual(active_states(self.saved((("DweButton01Behavior", "Ready"),), header=0), header=0),
                         {"p/DweButton01Behavior=Ready"})
        # The actor's flags and no graph: a copy whose behaviour graph is not ready is no reading.
        self.assertIsNone(active_states(bytes(8).hex()))
        self.assertIsNone(active_states("", header=0))

    def test_no_reply_or_broken_bytes_is_no_reading(self):
        from coop_harness.comparisons import active_states
        for broken in ("", None, "00", "zz", self.saved()[:-2], self.saved()[:30]):
            self.assertIsNone(active_states(broken), broken)

    def test_a_failed_read_ends_a_run_uncounted(self):
        # The reply's `{"ok": false}` has no state: without this a gap reads as an empty graph, apart.
        from coop_harness.comparisons import GraphApart, active_states
        apart = GraphApart()
        apart.observe(1, {"Idle"}, active_states(""), 11.0)
        apart.observe(1, {"Idle"}, active_states(""), 13.1)
        self.assertEqual(apart.finish(13.2), [])

    def test_a_watch_that_dies_leaves_no_open_run(self):
        from coop_harness.observations import Observations
        states = {"": self.saved((("m", "a"),)), "client": self.saved((("m", "b"),))}
        role = lambda name: {"role": name, "player": False, "mod": {"session_id": 1}, "placement": {"has_3d": True}, "state": {}}

        class Game:
            def __init__(self, name):
                self.name, self.calls = name, 0
                self.rpc_connections = {}
            def read_status(self):
                return {"world": {"1" if not self.name else "2": role("own" if not self.name else "copy")}}
            def rpc(self, request, timeout=3.0):
                self.calls += 1
                if self.calls > 2:
                    raise OSError("the game went away")
                return {"state": states[self.name]}
            def close(self):
                pass
        ctx = Observations()
        games = {"": Game(""), "client": Game("client")}
        ctx.game = lambda name="": games[name]
        watch = ctx.graph_watch_start(every=0.01)
        watch["thread"].join(5)
        self.assertFalse(watch["thread"].is_alive())
        self.assertEqual(watch["apart"].open, {})
        self.assertIn("no run", ctx.graph_watch_stop(watch))


class GraphExpectTests(unittest.TestCase):
    """expect's "graph" check: owner and copy read live; a watch that read too little fails, never passes."""

    def run_expect(self, games, value=None, field=None, seconds=0.6, within=1.0):
        from coop_harness.actions.repro import ReproActions
        from coop_harness.observations import Observations

        class Ctx(ReproActions, Observations):
            REPRO_HANDLES = {"wolf": {"host": 1, "guest": 2}}
            def failure(self, message):
                return AssertionError(message)
        ctx = Ctx()
        ctx.game = lambda name="": games[name]
        return ctx.expect("wolf", "graph", within=within, seconds=seconds, value=value, field=field)

    def games(self, owner_present=True, fail_after=None, replies=None):
        """replies(game name, call number): the rpc's reply, as Game.rpc gives it (None for a lost connection)."""
        state = ActiveStatesTests.saved((("m", "a"),))
        role = lambda name: {"role": name, "player": False, "mod": {"session_id": 1}, "placement": {"has_3d": True}, "state": {}}

        class Game:
            def __init__(self, name):
                self.name, self.calls, self.rpc_connections = name, 0, {}
            def read_status(self):
                if not self.name:
                    return {"world": {"1": role("own")} if owner_present else {}}
                return {"world": {"2": role("copy")}}
            def rpc(self, request, timeout=3.0):
                self.calls += 1
                if fail_after is not None and self.calls > fail_after:
                    raise OSError("the game went away")
                return replies(self.name, self.calls) if replies else {"state": state}
            def close(self):
                pass
        return {"": Game(""), "client": Game("client")}

    def test_agreeing_graphs_read_throughout_pass(self):
        self.assertGreater(self.run_expect(self.games())["samples"], 0)

    def test_a_pair_never_read_fails(self):
        with self.assertRaisesRegex(AssertionError, "read 0 times"):
            self.run_expect(self.games(owner_present=False))

    def test_a_watch_that_dies_fails(self):
        with self.assertRaisesRegex(AssertionError, "graph watch stopped"):
            self.run_expect(self.games(fail_after=1))

    def test_a_quiet_owner_fails_when_changes_are_asked_for(self):
        """120 uneventful seconds prove nothing about following: `value` asks for that many owner graph changes."""
        with self.assertRaisesRegex(AssertionError, "changed 0 times, fewer than 3"):
            self.run_expect(self.games(), value=3)

    def test_replies_that_are_no_reading_never_pass(self):
        """Game.rpc gives None on a lost connection; an error reply or broken bytes are no reading either."""
        for reply in (None, {"ok": False, "error": "no graph"}, {"state": "zz"}, {"state": bytes(8).hex()}):
            with self.subTest(reply=reply), self.assertRaisesRegex(AssertionError, "both read 0 times"):
                self.run_expect(self.games(replies=lambda name, call, reply=reply: reply))

    def test_missing_readings_are_no_owner_changes(self):
        """Codex on PR #38: one unchanged graph between missing replies counted 7 changes and passed value=3."""
        state = ActiveStatesTests.saved((("m", "a"),))
        replies = lambda name, call: {"state": state} if call % 2 else None
        with self.assertRaisesRegex(AssertionError, "changed 0 times|read .* times"):
            self.run_expect(self.games(replies=replies), value=3, seconds=1.5, within=2.0)

    def test_a_gap_in_readings_as_long_as_a_run_fails(self):
        state = ActiveStatesTests.saved((("m", "a"),))
        replies = lambda name, call: None if 3 <= call <= 8 else {"state": state}
        with self.assertRaisesRegex(AssertionError, "without a reading of both"):
            self.run_expect(self.games(replies=replies), seconds=3.0, within=1.0)

    def test_missing_readings_never_end_a_run_apart(self):
        """Codex on PR #38: a copy apart all along, with every third reply missing, passed: each gap ended the run."""
        turn, idle = ActiveStatesTests.saved((("m", "CannedTurnState"),)), ActiveStatesTests.saved((("m", "Idle"),))
        wrong = ActiveStatesTests.saved((("m", "LoopingTurnRight"),))

        def replies(name, call):
            if call % 3 == 0:
                return None
            return {"state": (turn if call % 2 else idle) if not name else wrong}
        with self.assertRaisesRegex(AssertionError, "apart for 1 s or more"):
            self.run_expect(self.games(replies=replies), field="CannedTurnState", value=1, seconds=3.2, within=1.0)

    def test_the_owner_must_enter_the_named_state(self):
        """A wolf scenario passes only on the canned turn it is about, not on any three changes."""
        idle, turn = ActiveStatesTests.saved((("m", "Idle"),)), ActiveStatesTests.saved((("m", "CannedTurnState"),))
        with self.assertRaisesRegex(AssertionError, "entered CannedTurnState 0 times"):
            self.run_expect(self.games(replies=lambda name, call: {"state": idle}), field="CannedTurnState")
        result = self.run_expect(self.games(replies=lambda name, call: {"state": turn if call % 3 == 0 else idle}),
                                 field="CannedTurnState", value=1, seconds=1.5, within=2.0)
        self.assertGreaterEqual(result["entered"], 1)


class GraphTraceObservers(unittest.TestCase):
    def test_graph_trace_attaches_and_releases_each_native_observer(self):
        # Graph events come from a sink. Input acceptance and actions come from separate observers.
        play = ROOT / "Code/harness/TestHarness/Play"
        fixture = (play / "GraphFixture.cpp").read_text()
        self.assertIn('aCommand == "anim_trace"', fixture)
        for call in ("Graphs::Trace(aRequest)", "Graphs::PollTrace()", "Graphs::StopTrace()"):
            self.assertIn(call, fixture)
        trace = (play / "GraphTrace.cpp").read_text()
        for observer, callback in (("g_eventObserver", "Input"), ("g_actionObserver", "Action")):
            with self.subTest(observer=observer):
                self.assertIn(f"{observer}.store(&{callback})", trace)
                self.assertIn(f"{observer}.store(nullptr)", trace)
        self.assertIn("animationGraphEvents.RegisterSink(&s_listener)", trace)
        self.assertIn("animationGraphEvents.UnRegisterSink(&s_listener)", trace)
        for kind in ("graph", "input", "action"):
            self.assertIn(f'"kind", "{kind}"', trace)
        self.assertIn('"taken", aTaken', trace)


class RidersBadClips(unittest.TestCase):
    """riders_smooth: a span of samples with no clip (a T-pose) is judged from its first sample, not sample to sample."""

    @staticmethod
    def samples(bad_seconds, rate=60):
        frames = [{"kind": "clips", "actor": 0x14, "t": int(i * 1e6 / rate), "clips": []} for i in range(int(bad_seconds * rate))]
        return frames + [{"kind": "clips", "actor": 0x14, "t": int(len(frames) * 1e6 / rate), "clips": ["idle"],
                          "detail": {"idle": {"loaded": True}}}]

    def test_a_second_with_no_clip_then_recovery_is_a_problem(self):
        from coop_harness.checks.riders import bad_clip_spans
        problems = bad_clip_spans("client", self.samples(1.2))
        self.assertEqual(len(problems), 1)
        self.assertIn("no clip playing for 1.2", problems[0])

    def test_a_blink_shorter_than_the_limit_passes(self):
        from coop_harness.checks.riders import bad_clip_spans
        self.assertEqual(bad_clip_spans("client", self.samples(0.05)), [])
