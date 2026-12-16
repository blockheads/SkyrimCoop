"""Replay chat controls and rendered spawns offline."""
import unittest
from unittest.mock import call, patch

from .checks import Missing, tools
from .common import ESCAPE_KEY, UP_KEY, WOLF
from .errors import TestFailure
from .actions import native_tools
from .test_join_evidence import offline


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
        ctx.player_command.side_effect = [view for n in (0, 2, 2, 3)
                                          for view in (dict(actors=[host] + owners[:n]), dict(actors=[guest] + copies[:n]))]
        ctx.player_record.side_effect = lambda who: dict(name=who)
        ctx.system_chat.return_value = ["host used /spawn wolf 2.", "guest used /spawn wolf."]
        ctx.game.return_value.rpc.return_value = dict(ok=True, forms=[dict(id=0xB83C2)])
        for who, text, count in (("host", "/spawn wolf 2", 2), ("guest", "/spawn wolf", 1)):
            pack = native_tools.NewActors(ctx)
            native_tools.command(ctx, who, text)
            pack.expect_wolves(count)
        ctx.game.return_value.rpc.assert_called_once_with(dict(cmd="npc_templates", actor=owners[2]["form"]))
        self.assertEqual(ctx.say.call_args_list, [call("host", "/spawn wolf 2"), call("guest", "/spawn wolf")])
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
