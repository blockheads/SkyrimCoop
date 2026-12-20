"""Chat, command notices, spawn counts and the guest's console from the two games' observations."""
import unittest
from unittest.mock import call, patch

from .checks import Missing, tools
from .common import FORM_DISABLED, UP_KEY, WORD_FUS
from .errors import Inconclusive, TestFailure
from .actions import interface as keys, native_tools
from .scenarios.movement import native_tools as scenario
from .test_native_evidence import actor
from .test_join_evidence import offline


def line(speaker, text):
    return dict(speaker=f"{speaker}:", text=text, system=False, perished=False)


class NativeTools(unittest.TestCase):
    def test_escape_must_not_send_the_draft_even_if_the_next_message_replaces_it(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = dict(frames=dict(frames=123))
        closed = dict(open=False, lines=[line("Rin", native_tools.DRAFT)])
        with patch.object(scenario, "release_in_chat", return_value=closed), self.assertRaisesRegex(TestFailure, "abandoned"):
            scenario.players_chat(ctx)
        ctx.say.assert_not_called()

    def test_the_two_host_wolves_must_still_be_there_after_the_guest_spawns_one(self):
        for lost in (True, False):
            ctx = offline()
            owners = [actor(0xff000100 + i, 100 + i) for i in range(3)]
            copies = [actor(0xff000200 + i, 100 + i, True) for i in range(3)]
            final = slice(2, 3) if lost else slice(3)
            ctx.player_command.side_effect = [dict(actors=actors[which])
                                              for which in (slice(0), slice(2), final, final, final)
                                              for actors in (owners, copies)]
            ctx.player_record.side_effect = lambda who: dict(name=who)
            ctx.system_chat.return_value = ["host used /spawn wolf 2.", "guest used /spawn wolf."]
            with self.subTest(lost=lost), patch.object(scenario, "set_time"), patch.object(scenario, "make_it_rain"):
                if lost:
                    with self.assertRaisesRegex(TestFailure, "expected 3") as failure:
                        scenario.commands_reach_everyone(ctx)
                    self.assertNotIsInstance(failure.exception, Inconclusive)
                else:
                    scenario.commands_reach_everyone(ctx)
                self.assertEqual(ctx.say.call_args_list, [call("host", "/spawn wolf 2"), call("guest", "/spawn wolf")])

    def test_release_even_when_opening_chat_fails(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = dict(
            player_id=2, session=dict(world_ready=True), player=dict(has_3d=True), kill_camera=False, menus=["HUD Menu"])
        ctx.player_rests.return_value = (0, 0, 0)
        ctx.my_position.return_value = (6, 0, 0)
        ctx.open_chat.side_effect = TimeoutError
        with self.assertRaises(TimeoutError):
            native_tools.release_in_chat(ctx, "guest")
        self.assertEqual([call.args for call in ctx.key.call_args_list],
                         [("guest", UP_KEY, True), ("guest", UP_KEY, False)])

    def test_w_goes_down_only_once_the_joins_fade_is_over(self):
        # 20261220-050446 (pair 2): W went down under the join's Fader Menu, which stayed 1.86 s, and never walked.
        ctx = offline()
        clear = dict(player_id=2, session=dict(world_ready=True), player=dict(has_3d=True), kill_camera=False)
        menus = iter([["HUD Menu", "Fader Menu"]] * 2 + [["HUD Menu"]])
        seen = []

        def status(live=False):
            seen.append(next(menus))
            return dict(clear, menus=seen[-1])

        ctx.game.return_value.read_status.side_effect = status
        ctx.player_rests.return_value = (0, 0, 0)
        ctx.my_position.return_value = (6, 0, 0)
        ctx.key.side_effect = lambda *args: self.assertEqual(seen[-1], ["HUD Menu"])
        ctx.open_chat.side_effect = TimeoutError
        with self.assertRaises(TimeoutError):
            native_tools.release_in_chat(ctx, "guest")
        self.assertEqual(len(seen), 3)
        self.assertEqual(ctx.key.call_count, 2)

        ctx = offline()
        ctx.game.return_value.read_status.return_value = dict(clear, menus=["HUD Menu", "Fader Menu"])
        with patch.object(keys, "until", side_effect=Inconclusive("fade never ended")), self.assertRaises(Inconclusive):
            native_tools.release_in_chat(ctx, "guest")
        ctx.key.assert_not_called()

    def test_the_chest_line_names_the_placed_chest(self):
        # 20261220-050559 (pair 2): a base id under the same name made the line "10D9FF.disable", refused as no reference.
        ctx = offline()
        with patch.object(native_tools, "until"):
            native_tools.guest_console_disables_chest(ctx)
        ctx.console_on.assert_called_once_with("guest", "C2CE8.disable")

    def test_a_player_who_resumes_walking_after_escape_fails_the_chat_check(self):
        ctx = offline()
        ctx.player_rests.side_effect = [(0, 0, 0), (9, 0, 0), (18, 0, 0)]
        ctx.my_position.return_value = (8, 0, 0)
        ctx.game.return_value.read_status.return_value = dict(
            player_id=2, session=dict(world_ready=True), player=dict(has_3d=True), kill_camera=False, menus=["HUD Menu"])
        ctx.chat.side_effect = [{"draft": "wow"}, {"open": False}]
        with self.assertRaisesRegex(TestFailure, "still moving") as failure:
            native_tools.release_in_chat(ctx, "guest")
        self.assertNotIsInstance(failure.exception, Inconclusive)

    def test_both_players_must_see_one_named_system_line(self):
        ctx = offline()
        ctx.player_record.return_value = {"name": "Ria"}
        line = "Ria used /weather rain."
        ctx.system_chat.return_value = [line]
        native_tools.command(ctx, "guest", "/weather rain")
        ctx.say.assert_called_once_with("guest", "/weather rain")
        for wrong in ([], [line, line], ["Ana used /weather rain."]):
            ctx.system_chat.side_effect = [[line], wrong, wrong, wrong]
            with self.subTest(lines=wrong):
                with self.assertRaisesRegex(TestFailure, "guest") as failure:
                    native_tools.command(ctx, "guest", "/weather rain")
                self.assertNotIsInstance(failure.exception, Inconclusive)

    def test_new_actors_need_distinct_owners_and_matching_rendered_copies(self):
        before = {"host": {0xff000001}, "guest": {0xff000002}}
        first = dict(form=0xff000003, base=0x23abe, subject=31, model=True, root=[1, 2, 3], dead=False, mode="local")
        second = dict(first, form=0xff000004, subject=32)
        host = [dict(first, form=0xff000001, subject=1), first, second]
        one = dict(first, form=0xff000005, mode="copy", ready=True, registration=1)
        two = dict(one, form=0xff000006, subject=32, registration=2)
        self.assertFalse(tools.spawn_problems(host, [two, one], before, 2))
        for guest in ([one], [one, one], [one, two, two], [one, dict(two, model=False)],
                      [one, dict(two, form=0xff000002)], [one, dict(two, base=0x23aba)]):
            with self.subTest(guest=guest):
                self.assertTrue(tools.spawn_problems(host, guest, before, 2))

    def test_each_player_reads_the_line_without_another_enter_and_never_the_abandoned_draft(self):
        ctx = offline()
        ctx.player_record.return_value = {"name": "Rin"}
        ctx.my_position.return_value = (0, 0, 0)
        hello, draft = line("Rin", "Hello"), line("Rin", native_tools.DRAFT)
        ctx.chat.side_effect = [dict(lines=None), dict(lines=[hello]), dict(lines=[hello])]
        native_tools.say_to_party(ctx, "guest", "Hello")
        ctx.say.assert_called_once_with("guest", "Hello")
        self.assertEqual(ctx.chat.call_args_list, [call("host")] * 2 + [call("guest")])
        ctx.chat.side_effect = [dict(lines=[hello, draft]), dict(lines=[hello])]
        with self.assertRaisesRegex(TestFailure, "abandoned") as failure:
            native_tools.say_to_party(ctx, "guest", "Hello")
        self.assertNotIsInstance(failure.exception, Inconclusive)
        ctx.chat.side_effect = None
        ctx.chat.return_value = dict(lines=[line("Ana", "Hello")])
        with self.assertRaisesRegex(TestFailure, "no player line from 'Rin'"):
            native_tools.say_to_party(ctx, "guest", "Hello")

    def test_typing_w_a_s_or_d_must_not_walk(self):
        ctx = offline()
        ctx.player_record.return_value = {"name": "Rin"}
        ctx.my_position.side_effect = [(0, 0, 0), (9, 0, 0)]
        with self.assertRaisesRegex(TestFailure, "moved 9.00 units"):
            native_tools.say_to_party(ctx, "guest", "wasd")

    def test_agreeing_on_the_weather_from_before_the_command_fails(self):
        def row(want, guest):
            return dict(want=want, guest=dict(override=guest))

        rain = native_tools.RAIN
        self.assertFalse(tools.weather(row(rain, rain), rain))
        self.assertEqual(len(tools.weather(row(0x81A, 0x81A), rain)), 1)
        self.assertEqual(len(tools.weather(row(rain, 0x81A), rain)), 1)
        with self.assertRaises(Missing):
            tools.weather(row(None, rain), rain)
        with self.assertRaises(Missing):
            tools.weather(row(rain, None), rain)
        self.assertTrue(tools.weather(row(0x81A, None), rain))


class GuestConsole(unittest.TestCase):
    def teach(self, *readings):
        ctx = offline()
        ctx.word_state.side_effect = [state for host, guest in readings for state in (host, guest)]
        ctx.game.return_value.read_status.side_effect = [dict(frames=dict(frames=f)) for f in (100, 159, 160)]
        native_tools.guest_console_teaches(ctx, WORD_FUS)
        return ctx

    def test_only_the_guest_learns_and_a_late_word_on_the_host_fails(self):
        none, both = (False, False), (True, True)
        ctx = self.teach((none, none), (none, (True, False)), (none, both), (none, both))
        self.assertEqual(ctx.console_on.call_args_list, [call("guest", "player.teachword 13E22"),
                                                         call("guest", "player.unlockword 13E22")])
        self.assertEqual(ctx.game.return_value.read_status.call_count, 3)
        with self.assertRaisesRegex(TestFailure, "host") as failure:
            self.teach((none, none), (none, both), (both, both))
        self.assertNotIsInstance(failure.exception, Inconclusive)
        with self.assertRaises(Inconclusive):
            self.teach((none, both))
        with self.assertRaises(Missing):
            tools.knows(dict(host=(None, False)), host=False)

    def test_one_new_wheel_in_each_game_whatever_lay_there_before(self):
        def play(*readings):
            ctx = offline()
            with patch.object(native_tools, "placed_refs", side_effect=readings):
                native_tools.guest_console_places_cheese(ctx)
            return ctx

        ctx = play([5], [5], [0xff000001], [], [0xff000001], [0xff000009])
        ctx.console_on.assert_called_once_with("guest", "player.placeatme 64B33 1")
        for wrong in ([], [0xff000009, 0xff00000a]):
            with self.subTest(guest=wrong), self.assertRaisesRegex(TestFailure, "guest"):
                play([], [], *[[0xff000001], wrong] * 3)

    def test_the_chest_goes_from_both_games(self):
        gone = dict(flags=FORM_DISABLED | 8)
        self.assertFalse(tools.disabled(dict(host=gone, guest=gone), FORM_DISABLED))
        self.assertEqual(tools.disabled(dict(host=gone, guest=dict(flags=8)), FORM_DISABLED), ["[guest] still enabled"])
        with self.assertRaises(Missing):
            tools.disabled(dict(host=gone, guest=None), FORM_DISABLED)

    def test_placing_an_npc_also_watches_for_one_of_the_guests_own(self):
        ctx = offline()
        ctx.expect_no_guest_npcs.side_effect = TestFailure("guest runs its own Lydia")
        with patch.object(native_tools, "NewActors") as placed, self.assertRaisesRegex(TestFailure, "its own Lydia"):
            native_tools.guest_console_places_npc(ctx, "A2C8E")
        placed.return_value.expect.assert_called_once_with(1)
        ctx.find.assert_called_once_with("Lydia", "lydia")
        ctx.console_on.assert_called_once_with("guest", "player.placeatme A2C8E 1")
