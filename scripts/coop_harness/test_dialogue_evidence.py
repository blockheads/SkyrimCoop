"""Replay dialogue manager replies, movie transitions, input and per-player effects."""
import collections
import json
import math
import unittest
from functools import partial
from pathlib import Path
from unittest.mock import Mock, call, patch

from .actions import dialogue as talk
from .checks import Missing, dialogue as rules
from .common import (ACTIVATE_KEY, CLAW_FOUND_LINES, CLAW_TOPIC, DOWN_KEY, GIFT_OF_CHARITY, GIVE_COIN_TOPIC,
                     NO_CLAW_LINE, TAB_KEY)
from .errors import GameCrash, Inconclusive, TestFailure as Failure
from .actions import claw_talk, inn_visit, lessons, lucan_counter, party_dialogue, talks
from .actions.alms import Beggar
from .actions.dialogue_witness import Witnessed
from .actions.native_followers import RECRUIT


def wait(description, poll, seconds, *, explain=None):
    if result := poll():
        return result
    raise Failure(f"Timed out after {seconds}s: {description} ({explain() if explain else ''})")


def wait_twice(description, poll, seconds, *, explain=None):
    """The deadline falls after the second reading."""
    if result := poll() or poll():
        return result
    raise Failure(f"Timed out after {seconds}s: {description} ({explain() if explain else ''})")


def state(speaker, menu=True):
    return dict(frame=10, menu=menu, open=True, speaker=speaker, speaker_talking=False, current_info=0,
                swf=dict(state=1, allow_progress=1, cursor_index=1),
                shared=dict(id=37, list=8, step=4, target=9, participants=[9], speaker=120, life=3,
                            forced=False, picked=""),
                options=[dict(topic=40, info=41, text="Rumors?", quest=70),
                         dict(topic=40, info=42, text="Trade [Rin]", quest=70)],
                choices=[dict(topic=40, info=41, eligible=[1, 9]), dict(topic=40, info=42, eligible=[9])],
                viewer=dict(position=[0, 0, 1], yaw=0, speaker=[0, 75, 1], look_limited=menu))


def line(playing):
    return dict(callback=-1, seconds=1.5 if playing else 0, sound=-1)


def refusal(*texts):
    return dict(lines=[dict(system=True, text=text) for text in texts])


class GuestPick(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = state(71, False), state(72)
        for row in (self.host, self.guest):
            row["options"][1]["topic"] = RECRUIT
            row["choices"] = [dict(topic=RECRUIT, info=42, eligible=[9])]
        self.answer = dict(self.host, current_info=42, shared=dict(self.guest["shared"], step=5, picked="Trade"))

    def lydia(self, *readings):
        ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        ctx.session_players.return_value = {"Rin": False}
        lines = dict(ok=True, topic_flags=0, lines=[dict(info=42, flags=0, said_once=False, reset=0, said_recently=False, passes=True)])
        ctx.player_command.side_effect = lambda game, request: lines if request["cmd"] == "judged_line" else dict(
            player_id=9)
        ctx.other_player.return_value = 0x2000
        ctx.dialogue.side_effect = readings
        ctx.pick_line_with_keys = partial(talk.DialogueActions.pick_line_with_keys, ctx)
        return ctx, Witnessed(ctx, dict(form=71, subject=120, position=[0, 75, 1]), 72)

    def test_blocked_approach_and_game_crash_do_not_start_a_conversation(self):
        for blocked, verdict in ((Failure("no clear spot"), Inconclusive), (GameCrash("crash"), GameCrash)):
            ctx, _ = self.lydia()
            ctx.spawn_host_npc.return_value = (71, 120, 72)
            ctx.place_before.side_effect = blocked
            with self.assertRaises(verdict), talks.speaker(ctx, "A2C8E") as npc:
                npc.guest.talks()
            ctx.activate_on.assert_not_called()
            ctx.tap_key.assert_not_called()
            ctx.remove_host_npc.assert_called_once_with(71)

    def test_the_guest_shows_the_shared_lines_though_the_hosts_closed_menu_found_another(self):
        # Belethor, 2026-12-18: the same three texts, the first by line 525988 in the shared list and 693822 on the host.
        def rows(guest, host=(1, 2), shared=(9, 2), texts=("Sell?", "Business?")):
            def listed(infos):
                return [dict(topic=40 + i, info=info, text=text) for i, (info, text) in enumerate(zip(infos, texts))]
            return dict(host=dict(options=listed(host), choices=[dict(topic=40 + i, info=info) for i, info in enumerate(shared)]),
                        guest=dict(options=listed(guest)))

        self.assertFalse(rules.shared_list(rows(guest=(9, 2))))
        self.assertIn("lines", " ".join(rules.shared_list(rows(guest=(1, 2)))))
        wrong = rows(guest=(9, 2))
        wrong["guest"]["options"][1]["text"] = "Bought?"
        self.assertIn("options in order", " ".join(rules.shared_list(wrong)))
        wrong["guest"]["options"].pop()
        self.assertEqual(len(rules.shared_list(wrong)), 2)
        self.assertTrue(rules.shared_list(dict(host=dict(options=[], choices=[]), guest=dict(options=[]))))
        with self.assertRaises(Missing):
            rules.shared_list(dict(rows((9, 2)), host=dict(options=[])))

    def test_a_host_only_line_is_not_a_guest_pick_even_when_the_names_match(self):
        for message in (self.host, self.guest):
            message["choices"][0]["eligible"] = [1]
        ctx, lydia = self.lydia(self.host, self.guest)
        with self.assertRaisesRegex(Failure, "guest 9 cannot pick"):
            lydia.guest_picks(RECRUIT)
        ctx.tap_key.assert_not_called()

    def test_a_guests_pick_waits_for_the_list_the_hosts_line_ends_with(self):
        # Belethor, 20261219-173712: the guest pressed on list 1 (INFO 806A4) as the host's line ended in list 2 (7F6BC).
        def rows(number, info, saying, *, shown=None):
            def state(listed):
                return dict(speaker=0x1A672, menu=True, speaker_talking=False, current_info=saying, swf=dict(state=1, allow_progress=1),
                            options=[dict(topic=0x7F6BB, info=info, text="Sell?")], shared=dict(id=347, step=1, list=listed))
            return dict(host=state(number), guest=state(shown or number))

        early, crossing, final = rows(1, 0x806A4, 0x28494), rows(2, 0x806A4, 0, shown=1), rows(2, 0x7F6BC, 0)
        moments = iter((early, crossing))
        ctx = Mock(failure=Failure, cleanup_errors=[], FAILING=False)
        ctx.wait_for.side_effect = lambda what, poll, seconds, explain=None: next(filter(None, (poll() for _ in range(5))))
        ctx.check_desync.return_value = []
        now = [early]

        def dialogue(who):
            if who in ("", "host"):
                now[0] = next(moments, final)
            return now[0]["host" if who in ("", "host") else "guest"]
        ctx.dialogue.side_effect = dialogue
        talk.DialogueActions.pick_with_keys(ctx, "guest", 0x7F6BB)
        ctx.pick_line_with_keys.assert_called_once()
        self.assertEqual(ctx.pick_line_with_keys.call_args.kwargs["state"]["shared"]["list"], 2)
        self.assertIn("host's line", " ".join(rules.final_list(early)))
        self.assertIn("list", " ".join(rules.final_list(crossing)))
        self.assertFalse(rules.final_list(final))

    def test_the_ready_list_needs_one_press_and_both_voices(self):
        ctx, lydia = self.lydia(self.host, self.guest, self.answer)
        lydia.guest_picks(RECRUIT)
        ctx.tap_key.assert_called_once_with("guest", ACTIVATE_KEY)
        self.assertEqual(ctx.dialogue.call_count, 3)
        ctx.voice.side_effect = [line(True), line(True)]
        lydia.expect_heard_by_both()
        self.assertEqual(ctx.voice.call_args_list, [call("host", 71), call("guest", 72)])
        ctx.voice.side_effect = [line(True), line(False)]
        with self.assertRaisesRegex(Failure, "voice timer"):
            lydia.expect_heard_by_both()
        for event in ctx.observe.call_args_list:
            json.dumps(event.kwargs)

    def test_bad_info_turn_and_picker_are_judged_on_that_reading_despite_a_failed_cleanup(self):
        answer = dict(self.answer, current_info=41, shared=dict(self.answer["shared"], id=90, step=6, target=1))
        ctx, _ = self.lydia(answer)
        ctx.spawn_host_npc.return_value = (71, 120, 72)
        ctx.close_dialogues.side_effect = Failure("close")
        wrong = "spoken INFO.*conversation.*step.*picker"
        with self.assertRaisesRegex(Failure, wrong), talks.speaker(ctx, "A2C8E"):
            talk.guest_answer(ctx, self.guest["shared"], 71, 9, [42])
        self.assertEqual(ctx.dialogue.call_count, 1)
        last = ctx.observe.call_args.kwargs
        self.assertEqual(last["row"], answer)
        self.assertEqual(len(last["differences"]), 4)
        ctx.remove_host_npc.assert_called_once_with(71)
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["close"])

    def test_valid_turn_with_wrong_info_times_out_on_that_exact_reading(self):
        answer = dict(self.answer, current_info=41)
        ctx, lydia = self.lydia(self.host, self.guest, answer)
        with self.assertRaisesRegex(Failure, "Timed out.*spoken INFO"):
            lydia.guest_picks(RECRUIT)
        self.assertEqual(ctx.dialogue.call_count, 3)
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
        ctx, _ = self.lydia(dict(self.guest, swf={"state": 1}))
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
        self.assertEqual(ctx.tap_key.call_args_list,
                         [call("client", key) for key in (DOWN_KEY, DOWN_KEY, ACTIVATE_KEY)])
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

    def test_a_created_speaker_keeps_its_full_unsigned_subject(self):
        subject = 0x80000000FF00093E
        rows = dict(host=state(71, False), guest=self.guest)
        for row in rows.values():
            row["shared"]["speaker"] = subject
        self.assertFalse(rules.together(rows, 71, 72, subject, 9, False))
        self.assertTrue(rules.together(rows, 71, 72, subject & 0xFFFFFFFF, 9, False))
        for row in rows.values():
            row["shared"]["speaker"] -= 1 << 64
        self.assertTrue(rules.together(rows, 71, 72, subject, 9, False))

    def test_witness_turn_look_and_step_are_independent(self):
        host = state(71, False)
        rows = dict(host=host, guest=self.guest)
        self.assertFalse(rules.together(rows, 71, 72, 120, 9, False))
        self.assertTrue(rules.together(rows, 71, 72, 120, 9, True))
        turn = dict(self.turn, participants=[1, 9])
        joined = {who: dict(state(form), shared=turn) for who, form in (("host", 71), ("guest", 72))}
        self.assertFalse(rules.together(joined, 71, 72, 120, 9, True))
        self.assertFalse(rules.same_step(turn, self.turn))
        self.assertEqual(len(rules.same_step(dict(turn, life=4, list=7, step=8), self.turn)), 3)
        with self.assertRaises(Missing):
            rules.together(dict(rows, guest=dict(self.guest, viewer={})), 71, 72, 120, 9, False)

    def test_rebuilding_the_same_lines_keeps_the_step_but_changing_a_line_does_not(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        lydia = self.witnessed(ctx)
        rows = dict(host=state(71, False), guest=self.guest)
        ctx.dialogue.side_effect = rows.get
        lydia.before = rows["host"]["viewer"]
        lydia.expect_started_by_guest_alone()
        for row in rows.values():
            row["shared"] = dict(row["shared"], list=9, response=5)
        self.guest["options"][1]["text"] = "Trade"  # now also available to the host
        lydia.expect_only_guest_talking()
        for wrong in ("Trade [Someone Else]", "Another choice"):
            self.guest["options"][1]["text"] = wrong
            with self.assertRaisesRegex(Failure, "guest options"):
                lydia.expect_only_guest_talking()
        self.guest["options"][1]["text"] = "Trade"
        self.guest["options"][0]["info"] += 1
        with self.assertRaisesRegex(Failure, "guest options"):
            lydia.expect_only_guest_talking()

    def test_join_reads_both_players_actual_labels_and_each_line_in_order(self):
        choices = rules.guest_choices(self.guest, "Rin")
        first = {"index": 0, "textField.text": "Rumors?"}
        second = {"index": 1, "textField.text": "Trade [Rin]"}
        rows = dict(host=[second, first], guest=[first, second])
        self.assertFalse(rules.visible_choices(rows, choices, "Rin"))
        rows["guest"][1] = dict(second, **{"textField.text": "Trade"})
        self.assertTrue(rules.visible_choices(rows, choices, "Rin"))
        rows["host"] = rows["guest"].copy()
        self.assertFalse(rules.visible_choices(rows, choices, "Rin"))
        rows["host"].pop()
        self.assertTrue(rules.visible_choices(rows, choices, "Rin"))
        rows["guest"] = [{"index": 0}, second]
        with self.assertRaises(Missing):
            rules.visible_choices(rows, choices, "Rin")

    def witnessed(self, ctx):
        ctx.session_players.return_value = {"Rin": False}
        ctx.player_command.return_value = dict(player_id=9)
        lydia = Witnessed(ctx, dict(form=71, subject=120, position=[0, 75, 1]), 72)
        lydia.turn, lydia.start = self.turn, self.host["viewer"]
        ctx.player_command.reset_mock()
        return lydia

    def test_witness_stops_on_lost_look_before_more_mouse_input(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.return_value = self.host
        with self.assertRaisesRegex(Failure, "free look"):
            self.witnessed(ctx).host_turns_away()
        ctx.player_command.assert_not_called()

    def test_a_missing_camera_stops_the_turn_without_a_verdict(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.return_value = dict(state(71, False), viewer={})
        with self.assertRaisesRegex(Inconclusive, "look_limited"):
            self.witnessed(ctx).host_turns_away()
        ctx.player_command.assert_not_called()

    def test_the_guest_leaves_alone_and_walks(self):
        closed = dict(menu=False, speaker=0, shared=dict(id=0))
        free = dict(world_ready=True, player_id=9, has_3d=True, menus=["HUD Menu"], kill_camera=False)
        rows = dict(host=closed, guest=closed, input=free)
        self.assertFalse(rules.out_of_conversation(rows))
        for change in (dict(guest=dict(closed, menu=True)), dict(host=dict(closed, shared=dict(id=37))),
                       dict(input=dict(free, menus=["Dialogue Menu"]))):
            self.assertTrue(rules.out_of_conversation(dict(rows, **change)))
        with self.assertRaises(Missing):
            rules.out_of_conversation(dict(rows, input={}))
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.return_value = self.host
        with self.assertRaisesRegex(Failure, "host joined"):
            self.witnessed(ctx).expect_guest_out()
        ctx.press.assert_not_called()

    def test_witness_thresholds(self):
        start = self.host["viewer"]
        self.assertTrue(rules.turned(dict(start, yaw=2.65), start))
        self.assertFalse(rules.turned(dict(start, yaw=math.pi), start))
        self.assertTrue(rules.walked_clear(dict(start, position=[0, -174, 1]), start))
        self.assertFalse(rules.walked_clear(dict(start, position=[0, -175, 1]), start))
        self.assertTrue(rules.stationary(start, dict(start, yaw=1, position=[0, 6, 1])))
        self.assertFalse(rules.elapsed_frames(610, 10, 600))
        self.assertTrue(rules.after_frames(610, 10, 600))
        self.assertTrue(rules.walked_after_exit([25, 0, 0], [0, 0, 0]))
        self.assertFalse(rules.walked_after_exit([26, 0, 0], [0, 0, 0]))

    def test_one_winner_survives_json_and_both_lists_return_one_step_later(self):
        request = {9: self.guest["options"][1]}
        accepted = dict(self.host, current_info=42, shared=dict(self.turn, picked="Trade", step=5))
        self.assertFalse(rules.winning(accepted, self.turn, json.loads(json.dumps(request))))
        self.assertTrue(rules.winning(dict(accepted, current_info=41), self.turn, request))
        rows = dict(host=accepted, guest=dict(self.guest, shared=accepted["shared"]))
        self.assertFalse(rules.restored(rows, self.turn, 1))
        self.assertTrue(rules.restored(rows, self.turn, 0))
        self.assertGreaterEqual(len(rules.restored(dict(rows, guest=dict(self.guest, menu=False, options=[])),
                                                   self.turn, 1)), 3)
        self.assertFalse(rules.restored(dict(host=self.host, guest=self.guest), self.turn, 0))

    def test_a_second_answer_or_replacement_is_terminal(self):
        def twice(description, poll, seconds, **kwargs):
            return poll() or poll()

        ctx = Mock(wait_for=twice, failure=Failure)
        npc = talks.Speaker(ctx, 71, 72)
        request = {9: self.guest["options"][1]}
        right = dict(self.host, current_info=42, shared=dict(self.turn, picked="Trade", step=5))
        for turn in (dict(right["shared"], step=6), dict(right["shared"], id=52)):
            bad = dict(right, shared=turn)
            ctx.dialogue.reset_mock()
            ctx.dialogue.side_effect = [bad, right]
            with self.assertRaisesRegex(Failure, "conversation|step"):
                npc.expect_winner(self.turn, request)
            self.assertEqual(ctx.dialogue.call_count, 1)
            ctx.dialogue.side_effect = [bad, self.guest, self.host, self.guest]
            with self.assertRaisesRegex(Failure, "conversation|step"):
                npc.expect_both_can_choose(self.turn, steps=0, seconds=10)
            self.assertEqual(ctx.dialogue.call_count, 3)
        ctx.dialogue.side_effect = [self.host, right]
        self.assertEqual(npc.expect_winner(self.turn, request), right["shared"])

    def refused_pick(self, chats, after):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.side_effect = [self.host, self.guest, self.host, self.guest, self.host, *after]
        ctx.chat.side_effect = chats
        npc = talks.Speaker(ctx, 71, 72)
        with npc.expect_refused(npc.host):
            npc.host.presses_activate()

    def test_a_refused_pick_tells_only_its_player_and_keeps_the_step(self):
        told, same = refusal(rules.REFUSAL), [self.host, self.guest] * 2
        self.refused_pick([refusal(), refusal(), told, refusal()], same)
        for chats in ([refusal()] * 4, [told] * 4, [refusal(), refusal(), told, told],
                      [refusal(), refusal(), refusal(), told]):
            with self.assertRaisesRegex(Failure, "refusals"):
                self.refused_pick(chats, same)
        with self.assertRaisesRegex(Inconclusive, "lines"):
            self.refused_pick([refusal(), refusal(), {}, refusal()], same)
        moved = dict(self.host, shared=dict(self.turn, step=5))
        with self.assertRaisesRegex(Failure, "step"):
            self.refused_pick([refusal(), refusal(), told, refusal()], [moved, self.guest] * 2)

    def test_a_click_needs_its_own_row_and_registers_once(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.dialogue.return_value = self.guest
        guest = talks.Speaker(ctx, 71, 72).guest
        with patch.object(talks.mouse, "calibrate"), patch.object(talks.mouse, "hover"), \
                patch.object(talks.mouse, "value", return_value="Trade [Rin]") as shown:
            ctx.menu_var.side_effect = ["", "Trade [Rin]"]
            guest.clicks(42)
            ctx.click.assert_called_once_with("guest")
            ctx.click.reset_mock()
            ctx.menu_var.side_effect = ["Trade [Rin]"]
            with self.assertRaisesRegex(Inconclusive, "already clicked"):
                guest.clicks(42)
            shown.return_value = "Rumors?"
            with self.assertRaisesRegex(Failure, "highlighted text"):
                guest.clicks(42)
            with self.assertRaisesRegex(Failure, "missing from"):
                guest.clicks(99)
            ctx.click.assert_not_called()

    def test_a_said_click_settles_on_the_line_without_its_players_name(self):
        """Menu.cpp's Answer writes HostDialogue::Reply's plain text over the clicked row."""
        ctx = Mock(wait_for=wait_twice, failure=Failure)
        ctx.dialogue.return_value = self.guest
        ctx.session_players.return_value = {"Rin": False, "Ana": True}
        guest = talks.Speaker(ctx, 71, 72).guest
        with patch.object(talks.mouse, "calibrate"), patch.object(talks.mouse, "hover"), \
                patch.object(talks.mouse, "value", return_value="Trade [Rin]"):
            for shown in (["Trade [Rin]", "Trade"], ["Trade", "Trade"]):
                ctx.menu_var.side_effect = ["", *shown]
                guest.clicks_and_says(42)
            for last in ("Trade [Rin]", "Rumors?", ""):  # It stays tagged, becomes another line or goes blank.
                ctx.menu_var.side_effect = ["", "Trade [Rin]", last]
                with self.subTest(last=last), self.assertRaisesRegex(Failure, "clicked text"):
                    guest.clicks_and_says(42)
            # A refused click gets no answer, so the row keeps its name.
            ctx.menu_var.side_effect = ["", "Trade", "Trade"]
            with self.assertRaisesRegex(Failure, "clicked text"):
                guest.clicks(42)

    def test_missing_start_frame_cannot_shorten_a_highlight_hold(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.game.return_value.read_status.return_value = dict(frames={})
        with self.assertRaises(Inconclusive):
            party_dialogue.Conversation(ctx, 110).expect_highlight_stays(60, host=0, guest=1)
        ctx.dialogue.assert_not_called()

    def test_double_click_stays_two_real_clicks_and_racing_guest_clicks_twice(self):
        ctx = Mock()
        talks.click_at(talks.Speaker(ctx, 71, 72).guest, [20, 30], 2)
        self.assertEqual(ctx.method_calls, [call.move_cursor("guest", [20, 30]), call.held_a_frame("guest"),
                                           call.click("guest"), call.click("guest")])

    def test_a_highlight_hold_stops_on_a_single_wrong_highlight(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.game.return_value.read_status.return_value = {"frames": {"frames": 1}}
        ctx.dialogue.side_effect = [dict(self.host, frame=62), dict(self.guest, frame=62)]
        party = party_dialogue.Conversation(ctx, 110)
        party.expect_highlight_stays(60, host=1, guest=1)
        ctx.dialogue.side_effect = [self.host, dict(self.guest, swf=dict(cursor_index=0))]
        with self.assertRaisesRegex(Failure, "guest highlight"):
            party.expect_highlight_stays(60, host=1, guest=1)
        self.assertEqual(ctx.dialogue.call_count, 4)


class PlayerEffects(unittest.TestCase):
    def test_claw_variants_require_both_local_counts_and_distinct_host_judgements(self):
        found = next(iter(CLAW_FOUND_LINES))
        readings = dict(host=dict(count=0, info=NO_CLAW_LINE), guest=dict(count=1, info=found))
        self.assertFalse(rules.claw_lines(readings, "guest", CLAW_FOUND_LINES, NO_CLAW_LINE))
        self.assertEqual(len(rules.claw_lines(readings, "host", CLAW_FOUND_LINES, NO_CLAW_LINE)), 4)
        choices = dict(options=[dict(topic=CLAW_TOPIC, info=i, text=str(i)) for i in (NO_CLAW_LINE, found)])
        self.assertFalse(rules.claw_offers(choices, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE))
        self.assertEqual(claw_talk.found_line(choices), found)
        choices["options"].pop(0)
        self.assertTrue(rules.claw_offers(choices, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE))
        self.assertFalse(rules.claw_offers(choices, CLAW_TOPIC, CLAW_FOUND_LINES))

    def test_a_resting_cursor_leaves_the_row_before_it_hovers_it(self):
        # dialogue-hover-while-guest-picks, 2026-12-18 09:34: the guest's keys recentred the host's list under its resting
        # cursor, so option 1 sat under it; move_cursor made no move and no rollover highlighted it.
        from .actions import dialogue_mouse as mouse
        for cursor, moves in (([500, 400], [[440, 400], [500, 400]]), ([200, 100], [[500, 400]])):
            with self.subTest(cursor=cursor):
                ctx = Mock()
                ctx.game_state.return_value = {"cursor": cursor}
                ctx.cursor_index.return_value = 1
                with patch.object(mouse, "target", return_value={"row": {"_width": 120.0}, "point": [500, 400]}):
                    mouse.hover(ctx, "", 1, [0.5, 0.5], settle=False)
                self.assertEqual([c.args[1] for c in ctx.move_cursor.call_args_list], moves)

    def test_a_character_unavailable_for_now_is_a_reading_to_wait_for(self):
        # dialogue-guest-leaves-mid-line, 2026-12-18 09:33: right after the guest rejoined, the host refused to judge
        # Lucan's line for the guest's character and the refusal ended the run.
        game = Mock()
        ctx = Mock(failure=Failure, game=Mock(return_value=game))
        game.rpc.return_value = dict(ok=False, error="the selected character is unavailable: travelling")
        with self.assertRaisesRegex(Missing, "FF000855: the selected character is unavailable: travelling"):
            talk.DialogueActions.judged_line(ctx, "", 0x5D46F, 0x13487, 0xFF000855)
        game.rpc.return_value = dict(ok=False, error="no such topic, speaker or player")
        with self.assertRaisesRegex(Failure, "no such topic"):
            talk.DialogueActions.judged_line(ctx, "", 0x5D46F, 0x13487, 0xFF000855)
        game.rpc.return_value = dict(ok=True, line=0x2D4A8)
        self.assertEqual(talk.DialogueActions.judged_line(ctx, "", 0x5D46F, 0x13487, 0xFF000855), 0x2D4A8)
        self.assertEqual(game.rpc.call_count, 3)

    def test_a_copy_says_only_its_owners_lines(self):
        # copy-ends-voice-line: a copy runs no AI (its package reads -1 by design), so what is checked is what it says.
        host = {"lydia_greet.fuz": 1}
        self.assertFalse(rules.copy_lines(dict(host=host, guest=dict(replayed={"lydia_greet.fuz": 1}), running_package=0)))
        own = rules.copy_lines(dict(host=host, guest=dict(replayed={"lydia_greet.fuz": 1}, own={"lydia_idle.fuz": 1}),
                                    running_package=0))
        self.assertEqual(own, ["the copy started lydia_idle.fuz itself (its own AI)", "lydia_idle.fuz: the copy 1, its owner 0"])
        self.assertEqual(rules.copy_lines(dict(host=host, guest=dict(replayed={"lydia_greet.fuz": 2}), running_package=0)),
                         ["lydia_greet.fuz: the copy 2, its owner 1"])
        self.assertEqual(rules.copy_lines(dict(host=host, guest={}, running_package=0x1A4B2)),
                         ["the copy runs package 1A4B2", "lydia_greet.fuz: the copy 0, its owner 1"])
        self.assertEqual(rules.copy_lines(dict(host={}, guest={}, running_package=0)), ["the host voiced nothing on the NPC"])

    def test_the_copys_lines_go_into_the_evidence_log(self):
        # Pair-2 11:24: the row keyed by (file, replayed) tuples could not be recorded ("keys must be str").
        ctx = Mock()
        ctx.voice_starts.return_value = {"lydia_greet.fuz": 1}
        ctx.voice_calls.return_value = collections.Counter({("lydia_greet.fuz", True): 1, ("lydia_idle.fuz", False): 1})
        ctx.actor_on.return_value = dict(ai=dict(running_package=0))
        seen = []
        with patch.object(talks, "check", side_effect=lambda ctx, label, row, rule: seen.append((json.dumps(row), rule(row)))):
            talks.Speaker(ctx, 0x13BBF, 0xFF000DBC).expect_copy_says_only_owner_lines()
        (recorded, problems), = seen
        self.assertEqual(json.loads(recorded)["guest"], dict(replayed={"lydia_greet.fuz": 1}, own={"lydia_idle.fuz": 1}))
        self.assertEqual(problems, ["the copy started lydia_idle.fuz itself (its own AI)", "lydia_idle.fuz: the copy 1, its owner 0"])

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

    def test_only_the_picker_gains_speech_and_one_persuasion(self):
        before = {who: dict(speech=(45, 2.0), persuasions=3) for who in ("host", "guest")}
        now = dict(before, guest=dict(speech=(45, 4.0), persuasions=4))
        self.assertFalse(rules.persuaded(now, before, "guest"))
        self.assertEqual(len(rules.persuaded(now, before, "host")), 4)
        self.assertEqual(len(rules.persuaded(before, before, "guest")), 2)
        self.assertTrue(rules.persuaded(dict(now, guest=dict(speech=(45, 4.0), persuasions=5)), before, "guest"))
        with self.assertRaises(Missing):
            rules.persuaded(dict(now, host={}), before, "guest")

    def test_only_the_guest_trains_and_pays_once(self):
        before = dict(skill=dict(host=(40, 2.0), guest=(30, 1.0)), gold=dict(host=500, guest=500, record=500))
        after = dict(skill=dict(before["skill"], guest=(31, 0.0)), gold=dict(host=500, guest=380, record=380))
        self.assertFalse(rules.trained(after, before))
        self.assertEqual(len(rules.trained(before, before)), 2)
        self.assertTrue(rules.trained(dict(after, gold=dict(host=440, guest=440, record=440)), before))
        self.assertTrue(rules.trained(dict(after, gold=dict(host=500, guest=380, record=500)), before))
        self.assertFalse(rules.same_progress(after, after))
        self.assertEqual(len(rules.same_progress(dict(after, gold=dict(host=500, guest=260, record=260)), after)), 1)
        with self.assertRaises(Missing):
            rules.trained(dict(after, gold=dict(host=500, guest=380, record=None)), before)

    def test_a_held_reading_fails_at_its_first_difference(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.game.return_value.read_status.side_effect = [{"frames": {"frames": n}} for n in (10, 71, 10, 12)]
        lessons.hold(ctx, "no training", lambda: 0, lambda n: rules.expect("menus", n, 0), frames=60)
        with self.assertRaisesRegex(Failure, "no training: menus 1"):
            lessons.hold(ctx, "no training", lambda: 1, lambda n: rules.expect("menus", n, 0), frames=60)

    def test_the_coin_blesses_its_giver_and_the_party_drops_the_odd_coin(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        blessing = {"effects": [dict(spell=GIFT_OF_CHARITY)]}
        brenuin = Beggar(ctx, 71, 72)
        coin, other = dict(topic=GIVE_COIN_TOPIC), dict(topic=40)
        before = {"": 10, "client": 10}
        ctx.player_snapshot.side_effect = [{"effects": []}, blessing]
        brenuin.expect_paid_once(coin, before)
        brenuin.expect_paid_once(other, before)
        self.assertEqual([c.args[1] for c in ctx.wait_golds.call_args_list], [before, before])
        for spells, verdict in (([blessing, blessing], Failure), ([{"effects": []}] * 2, Failure),
                                ([{}, blessing], Inconclusive)):
            ctx.player_snapshot.side_effect = spells
            with self.assertRaises(verdict) as raised:
                brenuin.expect_only_guest_blessed()
            self.assertIs(type(raised.exception), verdict)

    def test_a_private_line_carries_its_players_name_on_both_menus(self):
        named = dict(text="I'm not a Nord. [Rin]")
        self.assertFalse(rules.named_for(dict(host=named, guest=named), "Rin"))
        self.assertEqual(len(rules.named_for(dict(host=dict(text="I'm not a Nord."), guest=named), "Rin")), 1)
        self.assertEqual(len(rules.named_for(dict(host=named, guest=named), "Sam")), 2)

    def test_ai_staging_happens_only_once_even_when_setup_is_blocked(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        ctx.actor_on.return_value = dict(mod={"package_type": 2})
        rows = dict(host=dict(actors=[]), guest=dict(actors=[]))
        with patch.object(inn_visit.population, "census", return_value=rows), self.assertRaises(Inconclusive):
            inn_visit.Visit(ctx).guest_leaves()
        # The guest never reaches its disconnect.
        ctx.player_command.assert_called_once_with("guest", {"cmd": "copy_do_nothing", "actor": inn_visit.ORGNAR})

    def test_a_held_copy_must_retain_its_cell_and_never_keep_orphan_package_data(self):
        row = dict(copy=True, cell_attached=False, persistent=True, cell=9, extra_package=True, extra_package_data=True)
        self.assertFalse(rules.held(row))
        self.assertFalse(rules.held(row, row))
        self.assertEqual(len(rules.held(dict(row, cell=4, persistent=False, extra_package=False), row)), 3)
        with self.assertRaises(Missing):
            rules.held(dict(row, cell_attached=None))
        # Let go by its alias, Skyrim keeps it or collects it. A lone ExtraPackageData is what crashed its save.
        self.assertFalse(rules.let_go({}))
        self.assertFalse(rules.let_go(dict(deleted=True)))
        self.assertFalse(rules.let_go(dict(row, persistent=False)))
        self.assertEqual(rules.let_go(dict(row, extra_package=False)), ["ExtraPackageData without ExtraPackage"])

    def test_a_missing_clip_track_blocks_a_pass_but_does_not_erase_a_skipped_file(self):
        ctx = Mock(wait_for=wait, failure=Failure)
        lucan = lucan_counter.Lucan(ctx)
        lucan.crossings = (0, 1)
        lucan.film = Mock(dir=Path("counter"), actors={"": {71: "Lucan"}, "client": {72: "Lucan"}},
                          entries=[dict(kind="pos", game=game, who="Lucan", time=5) for game in ("", "client")])
        with self.assertRaisesRegex(Inconclusive, "host.*client"):
            lucan.expect_same_clips_between_crossings()
        lucan.film.entries.append(dict(kind="clips", game="", who="Lucan", time=1, clips=["B"],
                                       detail={"B": dict(loaded=False, at_end=True, local_time=0, duration=0)}))
        with self.assertRaisesRegex(Failure, "missing clip file") as failure:
            lucan.expect_same_clips_between_crossings()
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.assertEqual(ctx.observe.call_args.kwargs["differences"][1:], ["client missing clips for Lucan"])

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
