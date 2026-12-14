"""Replay the transfer, image clocks, chat controls and rendered spawns offline."""
import unittest
from unittest.mock import call, patch

from .checks import Missing, images, tools
from .common import ESCAPE_KEY, FADE_TO_BLACK_IMOD, UP_KEY, WOLF
from .errors import Inconclusive, TestFailure
from .scenarios import native_images, native_tools
from .test_join_evidence import offline


def effects(age, held=0.25):
    return [dict(form=images.HOLD, strength=held, animated=False),
            dict(form=images.SEQUENCE, strength=0.1000000015, animated=True, elapsed=age, duration=165)]


def counters(entries=0, chunks=0):
    rows = {"session pump us": dict(count=23)}
    if entries:
        rows["sent NotifyEntry bytes"] = dict(count=entries)
    if chunks:
        rows["sent NotifySaveChunk bytes"] = dict(count=chunks)
    return dict(counters=rows)


class LateImages(unittest.TestCase):
    def test_load_preserves_original_strength_and_only_live_clocks_follow_the_replacement(self):
        ctx = offline()
        ctx.start_session.return_value = dict(port=17)
        ctx.guest.read_status.return_value = dict(session=dict(state="ready"))
        ctx.player_command.side_effect = [counters(), counters(1), counters(2, 1), counters(2, 4), counters(3, 5)]
        saved = [dict(form=form, strength=0.1) for form in (images.HOLD, images.SEQUENCE)]
        ctx.screen.side_effect = [
            dict(images=[]), dict(images=effects(1, 0.1) + [dict(form=FADE_TO_BLACK_IMOD)]),
            dict(images=effects(4, 0.1)), dict(last_load=dict(number=1)), dict(images=effects(5)),
            dict(last_load=dict(number=2, images=saved), images=effects(6)),
            dict(images=effects(6)), dict(images=effects(5.5)), dict(images=effects(7.6)), dict(images=effects(7.5)),
            dict(images=[]), dict(images=[])]
        with (patch.object(native_images.population, "fresh"), patch.object(native_images.pickup, "connect"),
              patch.object(native_images, "log")):
            native_images.run(ctx)
        self.assertEqual([(c.args[2:], c.kwargs["on"]) for c in ctx.script_call.call_args_list], [
            (("Apply", [0.1]), images.HOLD), (("Apply", [0.1]), images.SEQUENCE),
            (("Apply", [0.1]), FADE_TO_BLACK_IMOD), (("Remove",), images.HOLD), (("Apply", [0.25]), images.HOLD),
            (("Remove",), images.HOLD), (("Remove",), images.SEQUENCE)])
        self.assertEqual(ctx.screen.call_count, 12)
        first, last = ctx.samples[-3]["row"], ctx.samples[-2]["row"]
        self.assertEqual(first["first"], 5.5)
        self.assertTrue(images.progress(first))
        self.assertFalse(images.progress(last))

    def test_a_clock_lost_for_one_poll_is_fatal_with_both_screens_in_the_record(self):
        ctx = offline()
        ctx.screen.side_effect = [dict(images=effects(5)), dict(images=effects(5)),
                                  dict(images=effects(3, 0.1)), dict(images=effects(4, 0.1)),
                                  dict(images=effects(10)), dict(images=effects(10))]
        with self.assertRaisesRegex(TestFailure, "out of sync.*host.*guest.*less than one second"):
            native_images.watch_clocks(ctx, 4)
        self.assertEqual(ctx.screen.call_count, 4)
        failed = ctx.samples[-2]
        self.assertEqual(failed["differences"], images.alignment(failed["row"]))
        self.assertEqual(len(failed["differences"]), 4)

    def test_a_replayed_fade_does_not_get_another_poll_and_removal_names_both_games(self):
        ctx = offline()
        ctx.screen.side_effect = [dict(images=effects(4)), dict(images=[dict(form=FADE_TO_BLACK_IMOD)])]
        with self.assertRaisesRegex(TestFailure, "guest.*expired"):
            native_images.watch_clocks(ctx, 4)
        self.assertEqual(ctx.screen.call_count, 2)
        self.assertEqual(len(images.cleared(dict(host=effects(6), guest=effects(7)))), 4)
        with self.assertRaises(Missing):
            images.cleared(dict(host=[]))

    def test_an_unreadable_clock_is_a_gap_and_a_reset_or_wrong_strength_cannot_set_the_start(self):
        ctx = offline()
        ctx.screen.return_value = dict(images=effects(None))
        with self.assertRaisesRegex(Inconclusive, "elapsed"):
            native_images.watch_clocks(ctx, 4)
        self.assertEqual(ctx.screen.call_count, 6)
        ctx.screen.side_effect = [dict(images=rows) for rows in
                                  (effects(3.9), effects(4), effects(6, 0.1), effects(6), effects(7), effects(7))]
        with self.assertRaisesRegex(TestFailure, "waiting for 9"):
            native_images.watch_clocks(ctx, 4)
        self.assertEqual(ctx.samples[-1]["row"]["first"], 7)

    def test_ready_or_failed_admission_ends_the_wait_before_another_action(self):
        ctx = offline()
        ctx.player_command.side_effect = [counters(), counters(3, 2), counters(2, 3)]
        ctx.screen.return_value = dict(last_load=dict(number=2))
        with self.assertRaisesRegex(TestFailure, "Missed the image transfer window"):
            native_images.replace_during_transfer(ctx, 4)
        ctx.script_call.assert_not_called()
        self.assertEqual(ctx.player_command.call_count, 2)
        ctx.guest.read_status.side_effect = [dict(session=dict(state="failed")), dict(session=dict(state="ready"))]
        with self.assertRaisesRegex(TestFailure, "Image transfer failed"):
            native_images.enter_party(ctx, 2, (0, 0))
        ctx.guest.read_status.assert_called_once_with(live=True)

    def test_unsent_counters_are_zero_but_malformed_or_missing_pump_data_is_not(self):
        self.assertEqual(images.sent(counters()), (0, 0))
        for row in ({}, dict(counters={}), counters(True, 1)):
            with self.subTest(row=row), self.assertRaises(Missing):
                images.sent(row)


def actor(form, subject, copy=False, base=0x23ABE):
    return dict(form=form, subject=subject, base=base, mode="copy" if copy else "local", dead=False,
                model=True, root=[0, 0, 0], ready=True, registration=4 if copy else 0, graph_tick=80, sit=0,
                position=[1, 2, 3], looks=True, outfit=True, hands=True, state=True, process=True)


class Commands(unittest.TestCase):
    def test_chat_release_keeps_both_the_five_unit_limit_and_the_input_state(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = dict(player_id=2, session=dict(world_ready=True),
            player=dict(has_3d=True), kill_camera=False, menus=["HUD Menu"])
        ctx.player_rests.side_effect = [(0, 0, 0), (7, 0, 0), (12, 0, 0)]
        ctx.my_position.side_effect = [(5, 0, 0), (6, 0, 0), (7, 0, 0)]
        ctx.chat.side_effect = [dict(draft="wow"), dict(open=False)]
        with patch.object(native_tools, "log"):
            native_tools.release_in_chat(ctx, "guest")
        ctx.tap_key.assert_called_once_with("guest", ESCAPE_KEY)
        self.assertEqual(ctx.key.call_args_list, [call("guest", UP_KEY, True), call("guest", UP_KEY, False)])
        row = ctx.samples[-1]["row"]
        self.assertFalse(tools.stopped(row))
        row["input"]["menus"].append("Journal Menu")
        row["after"][0] = 12.01
        self.assertEqual(len(tools.stopped(row)), 2)
        del row["input"]["kill_camera"]
        with self.assertRaises(Missing):
            tools.stopped(dict(row, after=row["resting"]))

    def test_the_guest_has_its_own_delivery_window_without_resending(self):
        ctx = offline()
        ctx.player_record.return_value = dict(name="Ria")
        line = "Ria used /weather rain."
        ctx.system_chat.side_effect = [[], [line], [], ["Ana used /weather rain."], [line, line]]
        with self.assertRaisesRegex(TestFailure, "guest.*2 system"):
            native_tools.command(ctx, "guest", "/weather rain")
        ctx.say.assert_called_once_with("guest", "/weather rain")
        self.assertEqual(ctx.system_chat.call_args_list, [call("host")] * 2 + [call("guest")] * 3)
        last = ctx.samples[-1]
        self.assertEqual(last["differences"], tools.notice(last["row"]))
        with self.assertRaises(Missing):
            tools.notice(dict(expected=line, lines=None))

    def test_time_crosses_midnight_without_accepting_one_screen_from_an_earlier_poll(self):
        ctx = offline()
        ctx.player_record.return_value = dict(name="Ana")
        ctx.system_chat.return_value = ["Ana used /settime 0 30."]
        ctx.calendar.side_effect = [dict(hour=h) for h in (23.9, 0.5, 22, 22, 0.5, 0.45, 0.59)]
        native_tools.set_time(ctx)
        self.assertEqual(ctx.samples[-1]["polls"], 3)
        ctx.say.assert_called_once_with("host", "/settime 0 30")
        self.assertEqual(ctx.calendar.call_count, 7)

    def test_two_host_spawns_then_one_guest_spawn_require_new_copies_and_wolf_ancestry(self):
        ctx = offline()
        host, guest = actor(0xff000010, (1 << 32) | 2, True), actor(0xff000011, (1 << 32) | 1, True)
        owners = [actor(0xff000100 + i, 100 + i) for i in range(3)]
        owners[2]["base"] = 999
        copies = [actor(0xff000200 + i, a["subject"], True, a["base"]) for i, a in enumerate(owners)]
        ctx.player_command.side_effect = [view for n in (0, 2, 3)
                                          for view in (dict(actors=[host] + owners[:n]), dict(actors=[guest] + copies[:n]))]
        ctx.player_record.side_effect = lambda who: dict(name=who)
        ctx.calendar.side_effect = [dict(hour=h) for h in (2, 3.5, 3.5)]
        ctx.system_chat.return_value = ["host used /settime 3 30.", "guest used /weather rain.",
                                        "host used /spawn wolf 2.", "guest used /spawn wolf."]
        ctx.game.return_value.rpc.return_value = dict(ok=True, forms=[dict(id=0xB83C2)])
        with (patch.object(native_tools.population, "fresh"), patch.object(native_tools.pickup, "connect"),
              patch.object(native_tools, "release_in_chat")):
            native_tools.run(ctx)
        ctx.game.return_value.rpc.assert_called_once_with(dict(cmd="npc_templates", actor=owners[2]["form"]))
        self.assertEqual(ctx.say.call_args_list[-2:], [call("host", "/spawn wolf 2"), call("guest", "/spawn wolf")])
        row = ctx.samples[-1]["row"]
        wolf = int(WOLF, 16)
        self.assertFalse(tools.wolves(row, wolf))
        row[-1]["templates"] = [dict(id=10)]
        self.assertTrue(tools.wolves(row, wolf))
        row[-1]["templates"] = [{}]
        with self.assertRaises(Missing):
            tools.wolves(row, wolf)

    def test_a_copy_must_match_across_the_whole_population_including_preexisting_subjects(self):
        host, guest = actor(0xff000019, 30), actor(0xff000020, 30, True)
        old = dict(guest, form=0xff000021)
        before = dict(host=[], guest=[old["form"]])
        self.assertTrue(tools.spawn_problems([host], [old, guest], before, 1))
        self.assertTrue(tools.spawn_problems([host], [dict(guest, root=None)], before, 1))
        del guest["registration"]
        with self.assertRaises(Missing):
            tools.spawn_problems([host], [guest], before, 1)
