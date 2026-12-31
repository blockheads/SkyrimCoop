"""What counts as a native guest kill, without a game or a command socket."""
import json
import tempfile
import unittest
from copy import deepcopy
from pathlib import Path
from unittest.mock import Mock, call, patch

from .checks import PLAYERS, pairs as checks
from .errors import Inconclusive, TestFailure
from .actions import native_pairs as pairs
from .offline import Failed as Failure, polls
from .scenarios.combat import native_pairs as scenario


def actor(form, life, registration, spot):
    return dict(form=form, life=life, registration=registration, position=spot, cell=pairs.HALL,
                model=registration + 1, graph=registration + 2,
                process=True, dead=False, lying=False, ground=True, health=3, restrained=True,
                weapon=pairs.IRON_SWORD, weapon_state=pairs.WEAPON_DRAWN, equipping=False, attacking=False,
                pair=False, flag=False, synced=False, queued=False, clip_death=False, deferred=0)


def observations():
    before = {}
    x, y, z = pairs.WOLF_SPOT
    lead = (x - pairs.MELEE_GAP, y, z)
    for n, who in enumerate(PLAYERS, 1):
        before[who] = dict(ok=True, ready=True, world=81, local=(1 << 32) + n, cell=pairs.HALL, controls=127,
                           blocked=False, camera=0, target=n,
                           watch=dict(accepted=1, delivered=1, cancelled=2, awards=1),
                           attacker=actor(0xFF000017 if who == "host" else 0x14, 1, n, lead),
                           victim=actor(0xFF000070 + n, 3, n + 8, pairs.WOLF_SPOT))
    before["guest"].update(attack_target=before["guest"]["victim"]["form"], should_attack_kill=True)
    after = deepcopy(before)
    for n, who in enumerate(PLAYERS, 1):
        row = after[who]
        row["victim"].update(dead=True, lying=True)
        row["watch"] = dict(instance=n, action=50, idle=61, start_us=1_100_000, exit_us=2_800_000,
                            settled=True, guest_fall=True, host_rest=True, cancelled=2,
                            accepted=n, delivered=n, awards=n,
                            replaced=False, observer_paired=False, kill_actor=0, kill_actor_us=0, kill_end_us=0,
                            dying=1, dying_us=2_200_000, deaths=1, death_us=2_700_000,
                            other_death_events=0, killer=row["attacker"]["form"])
    after["guest"]["watch"].update(start_us=1_000_000, kill_actor=1, kill_actor_us=2_100_000,
                                   kill_end_us=2_600_000, dying_us=2_120_000, killer=0)
    return before, after


class NativePairs(unittest.TestCase):
    def test_prepare_uses_the_hosts_new_wolf_and_its_guests_actual_copy(self):
        before, _ = observations()
        lead = before["guest"]["local"]
        wolf = dict(before["host"]["victim"], subject=72, base=int(pairs.WOLF, 16), root=pairs.WOLF_SPOT,
                    model=True, mode="local", graph_tick=120, sit=0, ready=False)
        copy = dict(wolf, form=before["guest"]["victim"]["form"], ready=True, mode="copy")
        initial = deepcopy(before)
        initial["host"]["victim"]["health"] = 24
        ctx = Mock(failure=Failure)
        ctx.player_command.side_effect = [
            {"actors": []}, {"actors": [wolf]}, {"actors": [wolf]}, {"actors": [copy]},
            *initial.values(), *initial.values(), *before.values(),
        ]
        ctx.wait_for.side_effect = polls(1)
        subjects, ready = pairs.prepare(ctx, lead)
        self.assertEqual(subjects, {"attacker": lead, "victim": 72})
        self.assertTrue(pairs.eligible(ready))
        ctx.place_before.assert_called_once_with("guest", copy["form"], pairs.MELEE_GAP, bearing=270)
        self.assertIn(call("guest", {"cmd": "population"}), ctx.player_command.call_args_list)
        ctx.mouse_on.assert_not_called()

    def test_staging_failure_leaves_vanilla_kill_move_settings_alone(self):
        ctx = Mock()
        before, _ = observations()
        for seat, game in enumerate(before.values(), 1):
            game.update(player_id=seat, player=dict(has_3d=True), line=dict(online=True),
                        session=dict(world=game["world"], world_ready=True, state="ready", transfer=seat == 2))
        ctx.player_command.side_effect = lambda who, request: before[who]
        with (patch.object(pairs.population, "fresh"), patch.object(pairs.pickup, "connect"),
              patch.object(pairs.arrival, "healthy"), patch.object(pairs, "prepare", side_effect=TimeoutError),
              self.assertRaises(TimeoutError)):
            scenario.run(ctx)
        ctx.console_on.assert_not_called()
        ctx.steam_command.assert_not_called()
        ctx.say.assert_not_called()

    def test_same_lives_and_action_can_have_different_local_ids(self):
        before, after = observations()
        self.assertTrue(pairs.eligible(before))
        self.assertFalse(checks.entry(after))
        self.assertFalse(checks.death(after))
        self.assertFalse(checks.problems(before, after))

    def test_host_may_play_its_own_event_and_death_can_finish_after_exit(self):
        before, after = observations()
        after["host"]["watch"].update(kill_actor=1, kill_actor_us=2_180_000)
        for row in after.values():
            row["watch"]["death_us"] = row["watch"]["exit_us"] + 150_000
        self.assertFalse(checks.problems(before, after))
        after["host"]["watch"]["kill_actor"] += 1
        self.assertIn("[host] KillActor observed 2 times", checks.problems(before, after))

    def test_both_games_need_the_same_reachable_pair_after_the_wolf_settles(self):
        before, _ = observations()
        for row in before.values():
            row["victim"]["position"] = (760.65, 2085.64, 6976)
            row["attacker"]["position"] = (760.65 - pairs.MELEE_GAP, 2085.64, 6976.35)
        self.assertTrue(pairs.eligible(before))
        guest = before["guest"]
        guest["attacker"]["position"] = (594.86, 2046.27, 6976.35)
        self.assertFalse(pairs.eligible(before))
        guest["victim"]["position"] = (594.86 + pairs.MELEE_GAP, 2046.27, 6976)
        self.assertFalse(pairs.eligible(before))

    def test_only_swing_at_the_ready_copy(self):
        for who, part, change in (
            ("host", "victim", dict(restrained=False)), ("host", "victim", dict(process=False)),
            ("guest", "victim", dict(health=0)), ("guest", "victim", dict(health=50)),
            ("guest", "attacker", dict(ground=False)), ("guest", "attacker", dict(weapon=0)),
            ("guest", "attacker", dict(synced=True)), ("guest", None, dict(attack_target=0x14)),
            ("guest", None, dict(should_attack_kill=False)),
        ):
            with self.subTest(who=who, part=part, change=change):
                before, _ = observations()
                row = before[who]
                (row[part] if part else row).update(change)
                self.assertFalse(pairs.eligible(before))

    def test_ordinary_hit_replacement_and_observer_cannot_pass(self):
        for change in (dict(instance=0), dict(start_us=0), dict(replaced=True),
                       dict(observer_paired=True), dict(idle=62), dict(action=1), dict(exit_us=0)):
            with self.subTest(change=change):
                before, after = observations()
                after["host"]["watch"].update(change)
                self.assertTrue(checks.problems(before, after))

    def test_wolf_needs_one_guest_kill_actor_during_the_pair(self):
        for change in (dict(kill_actor=0), dict(kill_actor=2), dict(kill_actor_us=0),
                       dict(kill_actor_us=800_000), dict(kill_actor_us=2_150_000),
                       dict(kill_end_us=2_000_000), dict(exit_us=2_000_000)):
            with self.subTest(change=change):
                before, after = observations()
                after["guest"]["watch"].update(change)
                self.assertTrue(checks.problems(before, after))

    def test_only_one_death_per_game_with_correct_credit_and_timing(self):
        for who in PLAYERS:
            for change in (dict(dying=0), dict(dying=2), dict(deaths=0), dict(deaths=2),
                           dict(killer=0x14), dict(other_death_events=1), dict(dying_us=2_000_000),
                           dict(death_us=2_000_000), dict(dying_us=3_220_000, death_us=3_250_000), dict(start_us=2_300_000)):
                with self.subTest(who=who, change=change):
                    before, after = observations()
                    after[who]["watch"].update(change)
                    self.assertTrue(checks.problems(before, after))

    def test_one_starter_task_award_and_shared_rest(self):
        for who, change in (
            ("guest", dict(accepted=1)), ("guest", dict(delivered=1)), ("guest", dict(cancelled=3)),
            ("guest", dict(awards=3)), ("host", dict(awards=2)), ("host", dict(delivered=2)),
            ("host", dict(guest_fall=False)), ("guest", dict(host_rest=False)), ("host", dict(settled=False)),
        ):
            with self.subTest(who=who, change=change):
                before, after = observations()
                after[who]["watch"].update(change)
                self.assertTrue(checks.problems(before, after))

    def test_identity_and_recovery_are_required_after_death(self):
        for part, change in (
            (None, dict(world=9)), (None, dict(local=1)), (None, dict(blocked=True)),
            (None, dict(controls=0)), (None, dict(camera=2)), (None, dict(target=5)),
            ("attacker", dict(dead=True)), ("attacker", dict(pair=True)), ("attacker", dict(flag=True)),
            ("victim", dict(life=4)), ("victim", dict(form=42)), ("victim", dict(registration=0)),
            ("victim", dict(graph=100)), ("attacker", dict(model=100)),
            ("victim", dict(dead=False)), ("victim", dict(synced=True)),
            ("victim", dict(queued=True)), ("victim", dict(clip_death=True)),
            ("victim", dict(lying=False)), ("victim", dict(position=(800, 2000, 6900))),
            ("victim", dict(deferred=2)), ("attacker", dict(deferred=1)),
        ):
            with self.subTest(part=part, change=change):
                before, after = observations()
                row = after["guest"]
                (row[part] if part else row).update(change)
                self.assertTrue(checks.problems(before, after))

    def test_walk_needs_local_movement_and_fresh_playback_on_the_same_host_copy(self):
        _, clean = observations()
        clean["guest"]["position"] = [600, 2048, 6978]
        copy = clean["host"]["attacker"]
        gait = dict(copy, frames=16, travelled=50, feet=30, first_tick=410, played_tick=500)
        for motion, change, expected in ((50, {}, True), (0, {}, False), (50, dict(graph=441), False),
                                         (50, dict(played_tick=410), False), (50, dict(feet=0), False)):
            with self.subTest(motion=motion, change=change):
                rows = {"guest": {"position": [600 - motion, 2048, 6978]}}
                self.assertEqual(not checks.walking(clean, rows, gait | change), expected)

    def test_failed_swing_releases_the_mouse_without_retry(self):
        ctx = Mock()
        ctx.mouse_on.side_effect = [TimeoutError, None]
        with self.assertRaises(TimeoutError):
            pairs.swing(ctx)
        self.assertEqual(ctx.mouse_on.call_args_list, [call("guest", "mousedown"), call("guest", "mouseup")])

    def test_a_failed_release_stops_the_action(self):
        ctx = Mock(cleanup_errors=[])
        ctx.mouse_on.side_effect = [None, OSError("release")]
        with patch.object(pairs.time, "sleep"), self.assertRaisesRegex(OSError, "release"):
            pairs.swing(ctx)

    def test_a_failed_release_does_not_erase_the_failed_press(self):
        ctx = Mock(cleanup_errors=[])
        ctx.mouse_on.side_effect = [TimeoutError, OSError("release")]
        with self.assertRaises(TimeoutError):
            pairs.swing(ctx)
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["release"])


class WatchedPair(unittest.TestCase):
    """Let one reading satisfy each wait, then change what happens after recovery."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.ctx = Mock(run_dir=Path(temp.name), failure=Failure, cleanup_errors=[])
        self.ctx.wait_for.side_effect = polls(1)
        self.before, self.after = observations()
        self.after["guest"]["position"] = [600, 2048, 6978]
        copy = self.after["host"]["attacker"]
        self.gait = dict(copy, frames=18, travelled=50, feet=30, first_tick=410, played_tick=500)
        self.ctx.player_command.return_value = {"actors": {str(copy["form"]): self.gait}}
        self.end = deepcopy(self.after)
        self.end["guest"]["attacker"]["weapon_state"] = pairs.WEAPON_SHEATHED
        self.stopped = []

    def status(self, ctx, who, op, **subjects):
        if op == "arm":
            return self.before[who]
        if op == "stop":
            self.stopped.append(who)
            return
        self.assertEqual(op, "read")
        row = (self.end if ctx.key_on.called else self.after)[who]
        if who == "guest" and ctx.hold_key.called:
            return row | {"position": [545, 2048, 6978]}
        return row

    def play(self, status=None):
        with (patch.object(pairs, "connect", return_value=1),
              patch.object(pairs, "prepare", return_value=({"attacker": 1, "victim": 3}, self.before)),
              patch.object(pairs, "swing") as swing,
              patch.object(pairs, "status", side_effect=status or self.status)):
            self.swing = swing
            scenario.run(self.ctx)

    def read(self):
        return json.loads((self.ctx.run_dir / "pair.json").read_text())

    def test_end_includes_the_inputs_after_recovery(self):
        self.play()
        self.swing.assert_called_once_with(self.ctx)
        self.ctx.hold_key.assert_called_once_with("guest", "s", 0.6)
        self.ctx.key_on.assert_called_once_with("guest", "r")
        self.assertEqual(self.stopped, ["host", "guest"])
        record = self.read()
        self.assertEqual(list(record["steps"]), ["armed", "start", "blow", "death", "recovered", "rested", "walked", "end"])
        self.assertEqual(record["gait"]["frames"], 18)
        self.assertEqual(record["steps"]["end"]["guest"]["attacker"]["weapon_state"], pairs.WEAPON_SHEATHED)

    def test_a_restless_body_gets_longer_than_the_controls(self):
        for row in self.after.values():
            row["watch"]["host_rest"] = False
        with self.assertRaisesRegex(Failure, "missing host_rest"):
            self.play()
        controls, body = [c.args[2] for c in self.ctx.wait_for.call_args_list[-2:]]
        self.assertEqual((controls, body), (10, pairs.BODY_REST))
        self.after["guest"]["blocked"] = True
        with self.assertRaisesRegex(Failure, "input blocked"):
            self.play()
        self.assertEqual(self.ctx.wait_for.call_args.args[2], 10)

    def test_guest_moved_but_host_copy_was_frozen(self):
        self.gait["played_tick"] = self.gait["first_tick"]
        with self.assertRaisesRegex(Failure, "host.*gait"):
            self.play()
        record = self.read()
        self.assertEqual(record["gait"]["played_tick"], 410)
        self.assertEqual(record["steps"]["walked"]["guest"]["position"][0], 545)
        self.assertEqual(self.stopped, ["host", "guest"])
        self.ctx.key_on.assert_not_called()

    def test_duplicate_after_recovery_survives_two_cleanup_errors(self):
        self.end["guest"]["watch"]["deaths"] = 2

        def broken_stop(ctx, who, op, **subjects):
            reply = self.status(ctx, who, op, **subjects)
            if op == "stop":
                raise OSError(who)
            return reply

        with self.assertRaisesRegex(Failure, "guest.*deaths 2"):
            self.play(broken_stop)
        self.swing.assert_called_once_with(self.ctx)
        self.ctx.key_on.assert_called_once_with("guest", "r")
        self.assertEqual([str(e) for e in self.ctx.cleanup_errors], ["host", "guest"])
        record = self.read()
        self.assertEqual(record["steps"]["recovered"]["guest"]["watch"]["deaths"], 1)
        self.assertEqual(record["steps"]["end"]["guest"]["watch"]["deaths"], 2)
        self.assertIn("deaths 2", str(record["differences"]["end"]))

    def test_stops_both_listeners_when_the_second_arm_reply_is_lost(self):
        def interrupted(ctx, who, op, **subjects):
            if who == "guest" and op == "arm":
                raise TimeoutError()
            return self.status(ctx, who, op, **subjects)

        with self.assertRaises(TimeoutError):
            self.play(interrupted)
        self.assertEqual(self.stopped, ["host", "guest"])
        self.assertEqual(list(self.read()["steps"]["armed"]), ["host"])
        self.swing.assert_not_called()

    def test_missing_death_names_the_game_and_keeps_the_last_sample(self):
        self.after["guest"]["watch"]["deaths"] = 0
        with self.assertRaisesRegex(Failure, "guest.*death"):
            self.play()
        self.assertEqual(self.read()["steps"]["death"]["guest"]["watch"]["deaths"], 0)
        self.swing.assert_called_once_with(self.ctx)
        self.ctx.key_on.assert_not_called()

    def test_losing_an_observation_is_distinct_from_a_missing_event(self):
        self.after["host"] = {}
        with self.assertRaisesRegex(Inconclusive, "host"):
            self.play()
        self.assertEqual(self.stopped, ["host", "guest"])
        self.ctx.key_on.assert_not_called()

    def test_duplicate_on_one_side_outranks_an_unavailable_observer(self):
        self.after["host"] = {}
        self.after["guest"]["watch"]["dying"] = 2
        with self.assertRaisesRegex(Failure, "guest.*dying 2"):
            self.play()
        self.assertEqual(self.read()["gaps"]["start"]["host"], {})

    def test_empty_reply_retries_the_read_only(self):
        answers = iter([{}])

        def dropped(ctx, who, op, **subjects):
            if op == "read" and who == "guest":
                return next(answers, self.status(ctx, who, op))
            return self.status(ctx, who, op, **subjects)

        self.ctx.wait_for.side_effect = polls(2)
        self.play(dropped)
        self.swing.assert_called_once_with(self.ctx)
        record = self.read()
        self.assertEqual(record["gaps"]["start"]["guest"], {})
        self.assertEqual(record["steps"]["start"]["guest"]["watch"]["instance"], 2)
        self.assertIn("end", record["steps"])

    def test_native_observer_lost_a_participant_during_play(self):
        self.after["host"] = dict(ok=False, error="pair victim graph changed")
        with self.assertRaisesRegex(Failure, "host.*victim graph changed") as raised:
            self.play()
        self.assertEqual(raised.exception.verdict, "FAIL")
        self.assertEqual(self.read()["gaps"]["start"]["host"], self.after["host"])

    def test_explicit_listener_error_keeps_the_last_complete_poll(self):
        self.no_pair("host")
        first = self.after["host"]
        answers = iter([first, dict(ok=False, error="pair attacker unavailable")])

        def lost(ctx, who, op, **subjects):
            if op == "read" and who == "host":
                return next(answers)
            return self.status(ctx, who, op, **subjects)

        self.ctx.wait_for.side_effect = polls(2)
        with self.assertRaisesRegex(Failure, "pair attacker unavailable"):
            self.play(lost)
        record = self.read()
        self.assertEqual(record["steps"]["start"]["host"]["watch"], first["watch"])
        self.assertEqual(record["gaps"]["start"]["host"]["error"], "pair attacker unavailable")

    def test_earlier_incomplete_start_cannot_prove_failure_after_a_final_gap(self):
        self.no_pair("host")
        answers = iter([self.after["host"], {}])

        def dropped(ctx, who, op, **subjects):
            if op == "read" and who == "host":
                return next(answers)
            return self.status(ctx, who, op, **subjects)

        def timeout(label, poll, timeout, *, explain):
            self.assertIsNone(poll())
            self.assertIsNone(poll())
            raise Failure(explain())

        self.ctx.wait_for.side_effect = timeout
        with self.assertRaisesRegex(Inconclusive, "missing host.*missing native pair start"):
            self.play(dropped)
        self.swing.assert_called_once_with(self.ctx)
        self.assertEqual(self.read()["gaps"]["start"]["host"], {})

    def test_read_timeout_leaves_room_for_another_observation(self):
        reply = self.ctx.game.return_value.rpc
        reply.return_value = None
        self.assertEqual(pairs.status(self.ctx, "host", "read"), {})
        self.assertLessEqual(reply.call_args.kwargs["timeout"], 0.5)

    def test_refused_arm_explains_why_the_input_was_never_sent(self):
        def refused(ctx, who, op, **subjects):
            if who == "guest" and op == "arm":
                return dict(ok=False, error="victim graph unavailable")
            return self.status(ctx, who, op, **subjects)

        with self.assertRaisesRegex(Inconclusive, "guest.*victim graph unavailable"):
            self.play(refused)
        self.swing.assert_not_called()
        self.assertEqual(self.stopped, ["host", "guest"])

    def test_arming_rechecks_the_pair_before_the_press(self):
        for changed, verdict in (({"should_attack_kill": False}, "INCONCLUSIVE"),
                                 ({"local": 77}, "FAIL")):
            def moved(ctx, who, op, **subjects):
                if who == "guest" and op == "arm":
                    return self.before[who] | changed
                return self.status(ctx, who, op, **subjects)

            with self.subTest(changed=changed), self.assertRaises(TestFailure) as raised:
                self.play(moved)
            self.assertEqual(raised.exception.verdict, verdict)
            self.swing.assert_not_called()

    def test_a_dip_in_control_after_the_walk_fails_even_if_the_end_is_clean(self):
        def blocked(ctx, who, op, **subjects):
            row = self.status(ctx, who, op, **subjects)
            if op == "read" and who == "guest" and ctx.hold_key.called and not ctx.key_on.called:
                return row | {"controls": 0}
            return row

        with self.assertRaisesRegex(Failure, "walked.*guest.*controls 0"):
            self.play(blocked)
        self.ctx.key_on.assert_not_called()

    def test_cannot_wait_out_a_body_that_stands_up_during_the_last_input(self):
        self.end["host"]["victim"]["lying"] = False

        def transient(label, poll, timeout, *, explain):
            if not self.ctx.key_on.called:
                return polls(1)(label, poll, timeout, explain=explain)
            result = poll()
            self.end["host"]["victim"]["lying"] = True
            return result or poll()

        self.ctx.wait_for.side_effect = transient
        with self.assertRaisesRegex(Failure, "end.*host.*lying"):
            self.play()

    def no_pair(self, who):
        idle = deepcopy(self.after[who])
        idle["victim"] = self.before[who]["victim"]
        idle["watch"].update(self.before[who]["watch"])
        idle["watch"].update(instance=0, start_us=0, kill_actor=0, dying=0, deaths=0)
        self.after[who] = idle

    def test_no_observed_response_cannot_prove_a_missing_pair(self):
        for who in PLAYERS:
            self.no_pair(who)
        with self.assertRaisesRegex(Inconclusive, "no.*response"):
            self.play()

    def test_death_without_a_pair_fails_and_says_what_happened(self):
        for row in self.after.values():
            row["watch"].update(instance=0, start_us=0)
        with self.assertRaisesRegex(Failure, "death without") as raised:
            self.play()
        self.assertEqual(raised.exception.verdict, "FAIL")

    def test_one_sided_start_fails_on_the_game_that_did_not_enter(self):
        self.no_pair("host")
        with self.assertRaisesRegex(Failure, "host.*missing native pair") as raised:
            self.play()
        self.assertEqual(raised.exception.verdict, "FAIL")
