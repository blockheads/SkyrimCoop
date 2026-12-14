"""Replay dialogue manager replies, movie transitions, input and per-player effects."""
import json
import math
import unittest
from pathlib import Path
from unittest.mock import Mock, call

from .actions import dialogue as talk
from .checks import Missing, dialogue as rules
from .common import ACTIVATE_KEY, CLAW_FOUND_LINES, CLAW_TOPIC, DOWN_KEY, NO_CLAW_LINE, TAB_KEY
from .errors import GameCrash, Inconclusive, TestFailure as Failure
from .scenarios import dialogue, dialogue_regression as mouse, dialogue_repro as repro, dialogue_witness as witness


def wait(description, poll, seconds, *, explain=None):
    if result := poll():
        return result
    raise Failure(f"Timed out after {seconds}s: {description} ({explain() if explain else ''})")


def state(speaker, menu=True):
    return dict(frame=10, menu=menu, open=True, speaker=speaker, speaker_talking=False, current_info=0,
                swf=dict(state=1, allow_progress=1, cursor_index=1),
                shared=dict(id=37, list=8, step=4, target=9, participants=[9], speaker=120, life=3,
                            forced=False, picked=""),
                options=[dict(topic=40, info=41, text="Rumors?", quest=70),
                         dict(topic=40, info=42, text="Trade [Rin]", quest=70)],
                viewer=dict(position=[0, 0, 1], yaw=0, speaker=[0, 75, 1], look_limited=menu))


def line(playing):
    return dict(callback=-1, seconds=1.5 if playing else 0, sound=-1)


class GuestPick(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = state(71, False), state(72)
        self.answer = dict(self.host, current_info=42, shared=dict(self.guest["shared"], step=5, picked="Trade"))

    def story(self, answer):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.spawn_host_npc.return_value = (71, 120, 72)
        ctx.dialogue.side_effect = [self.host, self.guest, self.guest, self.guest, answer, self.host, self.guest]
        ctx.voice.side_effect = [line(False), line(True), line(True)]
        return ctx

    def test_blocked_approach_and_game_crash_do_not_send_a_pick(self):
        for blocked, verdict in ((Failure("no clear spot"), Inconclusive), (GameCrash("crash"), GameCrash)):
            ctx = self.story(self.answer)
            ctx.place_before.side_effect = blocked
            with self.assertRaises(verdict):
                dialogue.scenario_dialogue_pick_reaches_host(ctx)
            ctx.activate_on.assert_not_called()
            ctx.tap_key.assert_not_called()
            ctx.remove_host_npc.assert_called_once_with(71)

    def test_gate_uses_the_actual_ready_cursor_and_one_press(self):
        ctx = self.story(self.answer)
        dialogue.scenario_dialogue_pick_reaches_host(ctx)
        ctx.tap_key.assert_called_once_with("client", ACTIVATE_KEY)
        self.assertEqual(ctx.dialogue.call_count, 7)
        self.assertEqual(ctx.voice.call_args_list, [call("", 71), call("", 71), call("client", 72)])
        for event in ctx.observe.call_args_list:
            json.dumps(event.kwargs)

    def test_bad_info_turn_and_picker_survive_cleanup_failure_without_a_fresh_read(self):
        answer = dict(self.answer, current_info=41, shared=dict(self.answer["shared"], id=90, step=6, target=1))
        ctx = self.story(answer)
        ctx.close_dialogues.side_effect = Failure("close")
        with self.assertRaisesRegex(Failure, "spoken INFO.*conversation.*step.*picker"):
            dialogue.scenario_dialogue_pick_reaches_host(ctx)
        self.assertEqual(ctx.dialogue.call_count, 5)
        last = ctx.observe.call_args.kwargs
        self.assertEqual(last["row"], answer)
        self.assertEqual(len(last["differences"]), 4)
        ctx.remove_host_npc.assert_called_once_with(71)
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["close"])

    def test_valid_turn_with_wrong_info_times_out_on_that_exact_reading(self):
        answer = dict(self.answer, current_info=41)
        ctx = self.story(answer)
        with self.assertRaisesRegex(Failure, "Timed out.*spoken INFO"):
            dialogue.scenario_dialogue_pick_reaches_host(ctx)
        self.assertEqual(ctx.dialogue.call_count, 5)
        last = ctx.observe.call_args.kwargs
        self.assertEqual(last["row"], answer)
        self.assertEqual(len(last["differences"]), 1)
        self.assertEqual(last["polls"], 1)

    def test_gate_requires_a_goodbye_on_both_games_or_the_entire_ordered_next_list(self):
        rows = dict(host=self.host, guest=self.guest)
        self.assertEqual(rules.followed(rows, 71, 72), [])
        for change in (dict(menu=False), dict(speaker=999), dict(swf=dict(state=1, allow_progress=0)),
                       dict(options=list(reversed(self.guest["options"])))):
            with self.subTest(change=change):
                self.assertTrue(rules.followed(dict(rows, guest=dict(self.guest, **change)), 71, 72))
        closed = dict(menu=False, speaker=0, shared=dict(id=0))
        self.assertEqual(rules.followed(dict(host=closed, guest=closed), 71, 72), [])
        self.assertEqual(len(rules.followed(dict(host=closed, guest=self.guest), 71, 72)), 2)
        self.assertTrue(rules.ended(dict(host=closed, guest=dict(closed, shared=dict(id=1))), released=True))
        with self.assertRaises(Missing):
            rules.ended(dict(host=closed, guest=dict(menu=False)))

    def test_missing_movie_and_voice_do_not_establish_readiness_or_silence(self):
        ctx = self.story(self.answer)
        ctx.dialogue.side_effect = [dict(self.guest, swf={"state": 1})]
        with self.assertRaisesRegex(Inconclusive, "allow_progress"):
            talk.ready(ctx, "client")
        self.assertEqual(ctx.dialogue.call_count, 1)
        ctx.voice.side_effect = [{}]
        with self.assertRaisesRegex(Inconclusive, "callback"):
            talk.wait_voice(ctx, "client", 72, playing=False, seconds=5)
        self.assertTrue(rules.voice(dict(callback=3, seconds=0, sound=99), playing=False))
        self.assertFalse(rules.voice(dict(callback=3, seconds=0, sound=-1), playing=False))
        self.assertEqual(len(rules.voice(dict(callback=3, seconds=0), playing=True)), 2)

    def test_each_arrow_waits_for_its_own_highlight_before_e(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.side_effect = [dict(self.guest, swf=dict(cursor_index=i)) for i in (-1, 0, 1)]
        talk.DialogueActions.pick_line_with_keys(ctx, "client", 1)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", key) for key in (DOWN_KEY, DOWN_KEY, ACTIVATE_KEY)])
        self.assertEqual(ctx.dialogue.call_count, 3)

    def test_tab_only_skips_a_spoken_line_and_never_repeats_after_a_gap(self):
        speaking = dict(self.guest, current_info=42)
        closed = dict(menu=False)
        for sequence, taps in (([closed], 0), ([self.guest, closed], 1), ([speaking, speaking, closed], 2)):
            ctx = Mock(wait_for=wait, failure=Failure)
            ctx.dialogue.side_effect = sequence
            talk.DialogueActions.leave_dialogue(ctx, "client")
            self.assertEqual(ctx.tap_key.call_args_list, [call("client", TAB_KEY)] * taps)
        ctx.dialogue.side_effect = [speaking, {}]
        ctx.tap_key.reset_mock()
        with self.assertRaises(Inconclusive):
            talk.DialogueActions.leave_dialogue(ctx, "client")
        ctx.tap_key.assert_called_once_with("client", TAB_KEY)


class SharedTurn(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = state(71), state(72)
        self.turn = self.host["shared"]

    def test_forced_greeting_replaces_the_journal_and_conversation_on_both_games(self):
        turn = dict(self.turn, forced=True, participants=[1, 9])
        rows = dict(host=dict(self.host, shared=turn), guest=dict(self.guest, shared=turn), journal=False)
        self.assertEqual(rules.switched(rows, 71, 72, 36), [])
        self.assertTrue(rules.switched(rows, 71, 72, turn["id"]))
        broken = dict(rows, journal=True, guest=dict(self.guest, menu=False, speaker=1))
        self.assertEqual(len(rules.switched(broken, 71, 72, 36)), 4)
        self.assertFalse(rules.topic_prefix(self.guest, [40]))
        self.assertTrue(rules.topic_prefix(self.guest, [41]))

    def test_witness_turn_look_and_step_are_independent(self):
        host = state(71, False)
        rows = dict(host=host, guest=self.guest)
        self.assertFalse(rules.together(rows, 71, 72, 120, 9, False))
        self.assertTrue(rules.together(rows, 71, 72, 120, 9, True))
        turn = dict(self.turn, participants=[1, 9])
        joined = {who: dict(state(form), shared=turn) for who, form in (("host", 71), ("guest", 72))}
        self.assertFalse(rules.together(joined, 71, 72, 120, 9, True))
        self.assertFalse(rules.same_step(turn, self.turn))
        self.assertEqual(len(rules.same_step(dict(turn, life=4, list=99, step=8), self.turn)), 3)
        with self.assertRaises(Missing):
            rules.together(dict(rows, guest=dict(self.guest, viewer={})), 71, 72, 120, 9, False)

    def test_witness_stops_on_lost_look_before_more_mouse_input(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.return_value = self.host
        with self.assertRaisesRegex(Failure, "free look"):
            witness.turn_away(ctx, self.turn, self.host["viewer"])
        ctx.player_command.assert_not_called()
        start = self.host["viewer"]
        self.assertTrue(rules.turned(dict(start, yaw=2.65), start))
        self.assertFalse(rules.turned(dict(start, yaw=math.pi), start))
        self.assertTrue(rules.walked_clear(dict(start, position=[0, -174, 1]), start))
        self.assertFalse(rules.walked_clear(dict(start, position=[0, -175, 1]), start))
        self.assertTrue(rules.stationary(start, dict(start, yaw=1, position=[0, 6, 1])))
        self.assertFalse(rules.elapsed_frames(610, 10, 600))
        self.assertTrue(rules.after_frames(610, 10, 600))

    def test_combat_and_refused_request_are_fatal_even_on_the_first_frame(self):
        for fighting in (True, False):
            ctx = Mock(wait_for=wait, failure=Failure)
            ctx.game.return_value.read_status.return_value = {"frames": {"frames": 10}}
            ctx.dialogue.return_value = self.guest
            with self.assertRaisesRegex(Failure, "guest dialogue menu"):
                dialogue.stay_out(ctx, fighting=fighting)
            self.assertEqual(ctx.dialogue.call_count, 2 if fighting else 1)

    def test_regression_winner_survives_json_and_recovery_keeps_both_lists_and_purses(self):
        request = {9: self.guest["options"][1]}
        accepted = dict(self.host, current_info=42, shared=dict(self.turn, picked="Trade", step=5))
        self.assertFalse(rules.winning(accepted, self.turn, json.loads(json.dumps(request))))
        self.assertTrue(rules.winning(dict(accepted, current_info=41), self.turn, request))
        paid = {"": 10, "client": 9}
        purses = {"host player": 10, "client copy": 10, "client player": 9, "host copy": 9}
        rows = dict(host=accepted, guest=dict(self.guest, shared=accepted["shared"]), purses=purses)
        self.assertFalse(rules.recovered(rows, self.turn, paid))
        broken = dict(rows, guest=dict(self.guest, menu=False, options=[]),
                      purses={"host player": 9, "client copy": 9, "client player": 8, "host copy": 8})
        self.assertGreaterEqual(len(rules.recovered(broken, self.turn, paid)), 5)
        self.assertFalse(rules.restored(dict(host=self.host, guest=self.guest), self.turn, 0))
        self.assertTrue(rules.restored(rows, self.turn, 0))

    def test_a_second_answer_or_replacement_is_terminal_for_both_mouse_paths(self):
        def twice(description, poll, seconds, **kwargs):
            return poll() or poll()

        ctx = Mock(wait_for=twice, failure=Failure)
        request = {9: self.guest["options"][1]}
        right = dict(self.host, current_info=42, shared=dict(self.turn, picked="Trade", step=5))
        for turn in (dict(right["shared"], step=6), dict(right["shared"], id=52)):
            bad = dict(right, shared=turn)
            ctx.dialogue.reset_mock()
            ctx.dialogue.side_effect = [bad, right]
            with self.assertRaisesRegex(Failure, "conversation|step"):
                mouse.wait_winner(ctx, self.turn, request, "one winning pick")
            self.assertEqual(ctx.dialogue.call_count, 1)
            ctx.dialogue.side_effect = [bad, self.guest, self.host, self.guest]
            with self.assertRaisesRegex(Failure, "conversation|step"):
                mouse.wait_restored(ctx, self.turn, 0, "refusal restores the prior turn", 10)
            self.assertEqual(ctx.dialogue.call_count, 3)
        ctx.dialogue.side_effect = [self.host, right]
        self.assertEqual(mouse.wait_winner(ctx, self.turn, request, "winning pick")["info"], 42)

    def test_missing_start_frame_cannot_shorten_a_highlight_hold(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.game.return_value.read_status.return_value = dict(frames={})
        with self.assertRaises(Inconclusive):
            repro.hold_highlights(ctx, {"guest": 1}, 60)
        ctx.dialogue.assert_not_called()

    def test_double_click_stays_two_real_clicks_and_racing_guest_clicks_twice(self):
        ctx = Mock()
        mouse.mouse_racing_pick(ctx, "client", [20, 30], 2)
        self.assertEqual(ctx.method_calls, [call.move_cursor("client", [20, 30]), call.held_a_frame("client"),
                                           call.click("client"), call.click("client")])

    def test_repro_stability_wait_stops_on_a_single_wrong_highlight(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.game.return_value.read_status.return_value = {"frames": {"frames": 1}}
        ctx.dialogue.side_effect = [dict(self.host, frame=62), dict(self.guest, frame=62)]
        repro.hold_highlights(ctx, {"host": 1, "guest": 1}, 60)
        ctx.dialogue.side_effect = [self.host, dict(self.guest, swf=dict(cursor_index=0))]
        with self.assertRaisesRegex(Failure, "guest highlight"):
            repro.hold_highlights(ctx, {"host": 1, "guest": 1}, 60)
        self.assertEqual(ctx.dialogue.call_count, 4)

    def test_walk_back_requires_actual_displacement_after_the_menu_closes(self):
        start = [0, 0, 0]
        row = dict(menu=True, frame=100, position=[0, 0, 150])
        self.assertTrue(rules.step_back(row, start, 10))
        self.assertFalse(rules.step_back(dict(row, frame=101), start, 10))
        self.assertFalse(rules.step_back(dict(row, menu=False), start, 10))
        self.assertTrue(rules.walked_after_exit([25, 0, 0], start))
        self.assertFalse(rules.walked_after_exit([26, 0, 0], start))

    def test_checkpoint_needs_both_players_controls_copies_clock_and_cell(self):
        good = dict(cell=11, online=True, hour=23, world_ready=True, player_id=1, menus=["HUD Menu"],
                    has_3d=True, kill_camera=False, others=["70"])
        rows = dict(host=good, guest=dict(good, player_id=9))
        self.assertFalse(rules.restored_world(rows, 11, 23))
        rows["guest"].update(cell=33, hour=4, online=False, others=[], menus=["Dialogue Menu"])
        self.assertEqual(len(rules.restored_world(rows, 11, 23)), 5)


class PlayerEffects(unittest.TestCase):
    def test_claw_variants_require_both_local_counts_and_distinct_host_judgements(self):
        found = next(iter(CLAW_FOUND_LINES))
        readings = dict(host=dict(count=0, info=NO_CLAW_LINE), guest=dict(count=1, info=found))
        self.assertFalse(rules.claw_lines(readings, "guest", CLAW_FOUND_LINES, NO_CLAW_LINE))
        self.assertEqual(len(rules.claw_lines(readings, "host", CLAW_FOUND_LINES, NO_CLAW_LINE)), 4)
        conditions = dict(host=[{"function": 47, "true": True}], guest=[{"function": 47, "true": False}])
        self.assertFalse(rules.claw_conditions(conditions, "guest"))
        self.assertEqual(len(rules.claw_conditions(conditions, "host")), 2)
        choices = dict(options=[dict(topic=CLAW_TOPIC, info=i, text=str(i)) for i in (NO_CLAW_LINE, found)])
        self.assertFalse(rules.claw_offers(choices, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE))
        self.assertEqual(dialogue.found_line(choices), found)
        choices["options"].pop(0)
        self.assertTrue(rules.claw_offers(choices, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE))
        self.assertFalse(rules.claw_offers(choices, CLAW_TOPIC, CLAW_FOUND_LINES))

    def test_stress_compares_multiplicity_and_stage_on_both_games(self):
        self.assertFalse(rules.voice_starts(dict(host={"a": 2}, guest={"a": 2})))
        self.assertEqual(len(rules.voice_starts(dict(host={"a": 2}, guest={"a": 1, "b": 1}))), 2)
        self.assertTrue(rules.voice_starts(dict(host={}, guest={})))
        self.assertFalse(rules.stages(dict(host=61, guest=61)))
        self.assertEqual(len(rules.stages(dict(host=60, guest=62))), 2)
        with self.assertRaises(Missing):
            rules.stages(dict(host=61))

    def test_said_once_response_and_next_info_must_agree(self):
        response = dict(data_info=5, texts=["Hello"])
        self.assertFalse(rules.responses(dict(host=response, guest=response)))
        self.assertEqual(len(rules.responses(dict(host=response, guest=dict(data_info=7, texts=[])))), 2)
        rows = {who: dict(options=[dict(topic=32, info=2, text="Other")]) for who in ("host", "guest")}
        self.assertFalse(rules.unsaid(rows, 32, [1, 2], 1))
        rows["guest"]["options"][0]["info"] = 1
        self.assertTrue(rules.unsaid(rows, 32, [1, 2], 1))

    def test_only_host_receives_private_refusal_and_only_guest_pays_for_training(self):
        msg = "I'm sorry Rin, you don't know how to say that."
        self.assertFalse(rules.refusal(dict(host=[msg], guest=[], current_info=0), 42))
        self.assertEqual(len(rules.refusal(dict(host=["wrong"], guest=[msg], current_info=42), 42)), 3)
        before = {"": (40, 2.0)}
        self.assertFalse(rules.training(dict(host=[40, 2], left=19), before, 20))
        self.assertEqual(len(rules.training(dict(host=[40, 4], left=20), before, 20)), 2)
        self.assertTrue(rules.persuasions({"": 1, "client": 1}, {"": 0, "client": 2}, "client"))
        self.assertFalse(rules.persuasions({"": 0, "client": 3}, {"": 0, "client": 2}, "client"))

    def test_ai_staging_happens_only_once_even_when_setup_is_blocked(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.actor_on.side_effect = [dict(role="copy"), dict(mod={"package_type": 2})]
        with self.assertRaises(Inconclusive):
            dialogue.scenario_released_copy_takes_up_its_ai(ctx)
        ctx.player_command.assert_called_once_with("client", {"cmd": "copy_do_nothing", "actor": dialogue.LUCAN})
        ctx.disconnect_client.assert_not_called()

    def test_a_held_copy_must_retain_its_cell_and_never_keep_orphan_package_data(self):
        row = dict(copy=True, cell_attached=False, persistent=True, cell=9, extra_package=True, extra_package_data=True)
        self.assertFalse(rules.held(row))
        self.assertFalse(rules.held(row, row))
        self.assertEqual(len(rules.held(dict(row, cell=4, persistent=False, extra_package=False), row)), 3)
        with self.assertRaises(Missing):
            rules.held(dict(row, cell_attached=None))

    def test_a_missing_clip_track_blocks_a_pass_but_does_not_erase_a_skipped_file(self):
        trace = Mock(entries=[], dir=Path("counter"), actors={"": {71: "Lucan"}, "client": {72: "Lucan"}})
        ctx = Mock(failure=Failure)
        with self.assertRaisesRegex(Inconclusive, "host.*client"):
            dialogue.require_clips_match(ctx, trace)
        trace.entries.append(dict(kind="clips", game="", who="Lucan", time=1, clips=["B"],
                                  detail={"B": dict(loaded=False, at_end=True, local_time=0, duration=0)}))
        with self.assertRaisesRegex(Failure, "missing clip file") as failure:
            dialogue.require_clips_match(ctx, trace)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.assertEqual(ctx.observe.call_args.kwargs["gaps"], ["client missing clips for Lucan"])

    def test_clip_start_match_uses_unique_starts_and_the_delay_window(self):
        def clip(game, at, name):
            return dict(game=game, who="Lucan", kind="clips", time=at, clips=[name],
                        detail={name: dict(duration=1, local_time=0, loaded=True, at_end=False)})

        entries = [clip("", 0, "A"), clip("client", 0, "A"), clip("", 2, "B"), clip("client", 3, "B"),
                   clip("", 5, "B"), clip("client", 5, "B")]
        self.assertEqual(rules.clip_mismatches(entries), ([], 0))
        entries[3]["time"] += 0.1
        self.assertEqual(len(rules.clip_mismatches(entries)[0]), 2)
        entries[3]["detail"]["B"].update(loaded=False, at_end=True)
        self.assertEqual(rules.skipped_clips(entries), ["[client] Lucan: B"])
        del entries[2]["detail"]["B"]["local_time"]
        with self.assertRaises(Missing):
            rules.clip_mismatches(entries)
