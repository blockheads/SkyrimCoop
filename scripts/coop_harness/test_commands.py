"""Commands and readings on a session without Skyrim."""
import argparse
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, Mock, patch

from coop_harness import Session
from coop_harness.errors import TestFailure
from coop_harness.checks import dialogue
from coop_harness.offline import Failed, polls


class SessionCommands(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    def test_a_menu_takes_a_pick_only_once_its_speaker_is_quiet_and_the_swf_allows(self):
        # The guest's menu at the copy's greeting end (dialogue.md "A press after a line's end").
        session = self.session
        states = [({'speaker_talking': True, 'swf': {'state': 1, 'allow_progress': 1}}, False),
                  ({'speaker_talking': False, 'swf': {'state': 1, 'allow_progress': 0}}, False),
                  ({'speaker_talking': False, 'swf': {'state': 1, 'allow_progress': 1}}, True)]
        for state, ready in states:
            session.dialogue = lambda instance, state=state: state
            self.assertEqual(session.menu_takes_pick('client'), ready, state)

    def test_a_pick_is_answered_by_its_own_line_in_the_next_turn(self):
        option = dict(topic=0x1001, info=0x2001, quest=0, text="News?")
        host = dict(speaker=0x123, menu=False, options=[option], swf=dict(state=-1, allow_progress=-1))
        turn = dict(id=8, step=2, target=6, participants=[6])
        for step, info in ((2, 0), (3, 0x2999), (3, option["info"])):
            answer = dict(host, shared=dict(turn, step=step), current_info=info)
            problems = dialogue.guest_line(answer, turn, host["speaker"], 6, {option["info"]})
            self.assertEqual(not problems, step == 3 and info == option["info"])

    def spawn_horse_session(self):
        session = self.session
        session.say = Mock()
        wolf = {str(0xFF000850): {"identity": {"race": 0x13744}}}
        horse = {str(0xFF000900): {"identity": {"race": 0x131FD}}}
        # An unrelated NPC loads first, then the horse.
        spawned = iter([{"local_actors": {}}, {"local_actors": wolf}, {"local_actors": {**wolf, **horse}}])
        last = {}
        session.local_player = Mock(side_effect=lambda game: last.update(next(spawned, last)) or dict(last))
        def wait_for(description, predicate, *args, **kwargs):
            while not (value := predicate()):
                pass
            return value
        session.wait_for = Mock(side_effect=wait_for)
        session.host_npc_state = Mock(return_value={"session_id": 7})
        session.copy_of = Mock(return_value=0xFF000A00)
        session.player_command = Mock(return_value={"owner": 0xDB1})
        session.faction_rank = Mock(return_value=1)
        session.actor_state = Mock(return_value={"mod": {"fade_state": 0}})
        return session

    def test_spawn_horse_types_the_dev_command_and_names_the_new_horse(self):
        session = self.spawn_horse_session()
        self.assertEqual(session.spawn_horse("client"), "horse")
        session.say.assert_called_once_with("client", "/spawn horse")
        self.assertEqual(session.handles()["horse"], {"host": 0xFF000900, "guest": 0xFF000A00})
        self.assertEqual(session.staged(), [("npc", 0xFF000900)])

    def test_spawn_horse_is_staged_for_cleanup_when_its_copy_never_comes(self):
        session = self.spawn_horse_session()
        session.handles()["horse"] = {"host": 0xFF000123}  # an older horse keeps its name
        session.copy_of = Mock(side_effect=TestFailure("no copy"))
        with self.assertRaises(TestFailure):
            session.spawn_horse("")
        self.assertEqual(session.staged(), [("npc", 0xFF000900)])
        self.assertEqual(session.handles()["horse"], {"host": 0xFF000123})

    def play_vanilla(self, control="host", built=True):
        session = self.session
        session.command_launch, session.command_duo = Mock(), Mock()
        args = argparse.Namespace(vanilla=True, control=control, attach=False)
        monitors = Mock(stdout="Monitors: 1\n 0: +*DP-1 2560/600x1440/340+0+0  DP-1\n")
        harness = Mock(exists=Mock(return_value=built))
        with patch("coop_harness.commands.VANILLA_HARNESS", harness), \
                patch("coop_harness.commands.subprocess.run", return_value=monitors), \
                patch("coop_harness.commands.subprocess.Popen") as view:
            session.command_play(args)
        return args, view

    def test_play_vanilla_boots_one_game_in_a_window_and_no_view(self):
        args, view = self.play_vanilla()
        self.session.command_launch.assert_called_once_with(args, _game=self.session.host)
        self.session.command_duo.assert_not_called()
        self.assertEqual(self.session.VISIBLE, {""})
        view.assert_not_called()

    def test_play_vanilla_refuses_a_guest_and_a_missing_stand_in(self):
        with self.assertRaisesRegex(TestFailure, "solo"):
            self.play_vanilla(control="guest")
        with self.assertRaisesRegex(TestFailure, "SkyrimCoopVanillaHarness"):
            self.play_vanilla(built=False)
        self.session.command_launch.assert_not_called()

    def test_a_rendered_npc_cannot_stand_in_for_the_other_player(self):
        ctx = self.session
        copy = dict(actual=[10, 20, 30], has_3d=True, other_player=True)
        npc = dict(copy, other_player=False)
        ctx.guest.read_status = Mock(return_value={"actors": {"125": copy, "127": npc}})
        for missing in (npc, dict(copy, has_3d=False), dict(copy, actual=None), dict(has_3d=True, actual=[1, 2, 3])):
            ctx.host.read_status = Mock(return_value={"actors": {"126": missing}})
            self.assertIsNone(ctx.both_see_each_other())
        ctx.host.read_status.return_value = {"actors": {"126": copy}}
        self.assertEqual(ctx.both_see_each_other(), {"host": {126: [10, 20, 30]}, "client": {125: [10, 20, 30]}})
        self.assertEqual(ctx.remote_npcs(ctx.actors_on("guest")), {127})

    def test_race_readout_uses_the_requested_games_status(self):
        self.session.host.read_status = Mock(return_value={"world": {"20": {"identity": {"race": 0x13746}}}})
        self.session.guest.read_status = Mock(return_value={"world": {"20": {"identity": {"race": 0x13741}}}})
        self.assertEqual(self.session.race_of("", 20), 0x13746)
        self.assertEqual(self.session.race_of("client", 20), 0x13741)

    def test_a_pose_node_spelled_in_another_case_is_the_same_node(self):
        from coop_harness.comparisons import pose_difference
        node = {"position": [1.0, 2.0, 3.0], "rotate": [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0]}
        self.assertEqual(pose_difference({"Cracks": node}, {"cracks": node}), "")

    def test_a_gait_window_with_nothing_drawn_proves_nothing(self):
        from coop_harness.comparisons import unwatched_games
        self.assertEqual(unwatched_games({}), ["host", "client"])
        self.assertEqual(unwatched_games({"host": 160.0, "client": 0.0}), ["client"])

    def test_a_graph_check_turned_off_fails_the_stream_check_at_once(self):
        from coop_harness.actions.repro import ReproActions
        ctx = Mock()
        ctx.failure = Failed
        ctx.graph_stream.side_effect = lambda game, request: ReproActions.graph_stream(ctx, game, request)
        ctx.game.return_value.rpc.return_value = {"ok": False, "error": "graph comparison disabled by SKYRIMCOOP_GRAPH_CHECK"}
        ctx.game.return_value.name = ""
        with self.assertRaisesRegex(Failed, r"\[host\] graph_stream .*disabled by SKYRIMCOOP_GRAPH_CHECK"):
            ReproActions.graph_stream_check(ctx, seconds=0.1)
        ctx.game.return_value.rpc.assert_called_once_with({"cmd": "graph_stream", "take": True})
        ctx.wait_for.assert_not_called()

    def test_vanilla_ref_steps_turn_the_trace_off_when_the_arrival_fails(self):
        from coop_harness.actions.repro import RefSteps
        with tempfile.TemporaryDirectory() as tmp:
            ctx = Mock()
            ctx.game.return_value.control = Path(tmp)
            ctx.console_on.side_effect = TestFailure("coc failed")
            with self.assertRaises(TestFailure):
                RefSteps.ref_steps(ctx, [0x13489], vanilla=True, arrive="Riverwood")
            self.assertFalse((Path(tmp) / "ref_trace.on").exists())

    def test_vanilla_ref_steps_count_jumps_in_the_traced_window(self):
        from coop_harness.actions.repro import RefSteps
        with tempfile.TemporaryDirectory() as tmp:
            trace = Path(tmp) / "ref_trace.txt"
            # A walk of 1 unit a frame, then one 39-unit position write, then a row past the window and a half line.
            lines = [f"{i * 16000} 13489 {float(i)} 0 0" for i in range(10)] + ["160000 13489 48.0 0 0",
                     "5000000 13489 400.0 0 0", "5016000 13489"]
            ctx = Mock()
            ctx.game.return_value.control = Path(tmp)
            ctx.wait_for.side_effect = lambda what, ready, seconds: trace.write_text("\n".join(lines)) or ready()
            result = RefSteps.ref_steps(ctx, [0x13489], seconds=1.0, vanilla=True)
            self.assertEqual(result["00013489"], {"travelled": 48, "frames": 10, "moving_frames": 10, "jumps": 1,
                                                  "biggest": 39.0})
            self.assertFalse((Path(tmp) / "ref_trace.on").exists())


class RaceTab(unittest.TestCase):
    """clicks_race_tab against a fake race menu whose movie can miss the cursor's move: a press away from its pointer
    only brings the pointer (RaceSexMenu 52387, docs/re/systems/race-menu.md)."""
    def click(self, pointer, takes=True, unread=0, missed=0):
        from coop_harness.actions.join import JoinActions
        from coop_harness.common import BODY_TAB
        menu = {"pointer": pointer, "arrow": "out", "events": [], "clicks": 0, "unread": unread, "missed": missed}
        def command(_, request):
            menu["events"].append("down" if request["down"] else "up")
            if request["down"]:
                if menu["pointer"] == BODY_TAB and takes:
                    menu["arrow"] = "down"
                if menu["missed"]:
                    menu["missed"] -= 1
                else:
                    menu["pointer"] = BODY_TAB
            else:
                menu["clicks"] += menu["arrow"] == "down"
                menu["arrow"] = "over"
        def menu_var(_, __, path):
            if path.endswith("._xmouse") or path.endswith("._ymouse"):
                return menu["pointer"][path.endswith("._ymouse")]
            if menu["unread"]:  # an RPC with no answer
                menu["unread"] -= 1
                return None
            return menu["arrow"]
        ctx = MagicMock()
        ctx.failure = Failed
        ctx.player_command.side_effect, ctx.menu_var.side_effect, ctx.wait_for.side_effect = command, menu_var, polls(5)
        ctx.race_pointer.side_effect = lambda: JoinActions.race_pointer(ctx)
        try:
            JoinActions.clicks_race_tab(ctx)
        finally:
            self.events = menu["events"]
        return len(self.events) // 2, menu["clicks"]

    def test_a_pointer_on_the_arrow_takes_one_click(self):
        from coop_harness.common import BODY_TAB
        self.assertEqual(self.click(BODY_TAB), (1, 1))

    def test_a_pointer_elsewhere_takes_a_second_click(self):
        self.assertEqual(self.click((257, 36)), (2, 1))

    def test_an_unread_arrow_state_is_read_again_not_clicked_again(self):
        from coop_harness.common import BODY_TAB
        self.assertEqual(self.click(BODY_TAB, unread=2), (1, 1))

    def test_an_arrow_that_takes_no_press_fails(self):
        with self.assertRaises(Failed):
            self.click((257, 36), takes=False)

    def test_a_press_the_menu_missed_is_made_again(self):
        self.assertEqual(self.click((0, 0), missed=1), (3, 1))

    def test_a_pointer_that_never_comes_lets_the_button_go(self):
        with self.assertRaises(TestFailure):
            self.click((257, 36), missed=3)
        self.assertEqual(self.events, ["down", "up"] * 3)


class ProfileBudgetTests(unittest.TestCase):
    """coop_test.py profile: a vanilla game's window from its histogram, and the budget verdicts."""

    def window(self, long_frames=0, earlier_load=False):
        before, after = {"histogram": [0] * 1291, "time": 0, "stalls": 1}, {"histogram": [0] * 1291, "time": 60, "stalls": 4, "perf": {}}
        before["histogram"][16] = 500  # before the window: must not count
        if earlier_load:
            before["histogram"][1290] = 1  # a 52 s load before the window
            after["histogram"][1290] = 1
        after["histogram"][16] = 500 + 900
        after["histogram"][33] = 90
        after["histogram"][1000 + 30] += long_frames  # 4000-4100 ms
        return before, after

    def test_percentiles_are_the_windows(self):
        from coop_harness.profiling import histogram_percentiles
        before, after = self.window()
        self.assertEqual(histogram_percentiles(before, after), {"p50": 16.5, "p95": 33.5, "p99": 33.5, "max": 34.0})
        self.assertEqual(histogram_percentiles(after, after), {})

    def test_long_frames_keep_their_size(self):
        from coop_harness.profiling import histogram_percentiles
        before, after = self.window(long_frames=20)  # 2% of the window's frames at about 4 s
        self.assertEqual(histogram_percentiles(before, after)["p99"], 4050.0)
        before, after = self.window(long_frames=1, earlier_load=True)
        self.assertEqual(histogram_percentiles(before, after)["max"], 4100.0)  # not the earlier load's

    def test_budget_says_which_limit(self):
        from coop_harness.profiling import check_budget, histogram_percentiles, parse_budget
        before, after = self.window()
        after["perf"]["frame_ms"] = histogram_percentiles(before, after)
        game = Mock(); game.name = ""
        verdicts = check_budget(parse_budget("p95=33,p99=70,stalls_per_min=6"), [game], {"": before}, {"": after})
        self.assertEqual([within for _, within in verdicts], [False, True, True])
        self.assertIn("host p95 33.5 (budget 33): OVER", verdicts[0][0])
        with self.assertRaises(ValueError):
            parse_budget("median=3")

    def test_wine_paths(self):
        from coop_harness.profiling import windows_path
        if os.name == "nt":
            self.skipTest("Wine's drives")
        self.assertEqual(str(windows_path("Z:\\a\\b.txt")), "/a/b.txt")
        self.assertIsNone(windows_path("C:\\windows\\ntdll.dll"))
        self.assertEqual(str(windows_path("C:\\windows\\ntdll.dll", "/p/drive_c")), "/p/drive_c/windows/ntdll.dll")
