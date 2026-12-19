#!/usr/bin/env python3
"""The repro MCP's robustness (docs/design/repro-mcp.md, Robustness): reload, rounds, the trace and log reads, the
export of verbs and rounds, the duo refusal for bare sessions, and the scenario-origin check."""
import contextlib
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import unittest.mock
from pathlib import Path
from unittest.mock import Mock, call, patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_scenarios  # noqa: E402
from coop_harness import game as game_module, mcp_tools  # noqa: E402
from coop_harness.actions import repro, together  # noqa: E402
from coop_harness.actions.together import TogetherActions  # noqa: E402
from coop_harness.duo_lock import Token, holds_duo  # noqa: E402
from coop_harness.errors import Inconclusive, TestFailure  # noqa: E402
from coop_harness.objects import AnimTrace, trace_lines  # noqa: E402


class FakeSession:
    """The Session as the tools see it: verbs, the recorder, a plugin log."""

    def __init__(self, log_path=None):
        self.calls, self.recorded, self.log_path = [], [], log_path

    def failure(self, text):
        return TestFailure(text)

    def record_call(self, tool, arguments, ok, result=None):
        self.recorded.append(tool)

    def plugin_log(self, name):
        return self.log_path

    def swing(self, instance="", times=1):
        """Swings."""
        self.calls.append((instance, times))
        if len(self.calls) == 3:
            raise TestFailure("the third swing missed")
        return {"crossed": len(self.calls) == 4}


class Server:
    def __init__(self):
        self.tools = {}

    def add_tool(self, function, name):
        self.tools[name] = function


def registered(session):
    state = {"session": session, "duo": {}, "jobs": {}, "trace": None, "logs": {}}
    mcp_tools.register(Server(), state)
    return state


class Tools(unittest.TestCase):
    def setUp(self):
        # Rounds and large results must not share the running server's output directory.
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        output = patch.object(mcp_tools, "TEST_HOME", Path(folder.name))
        output.start()
        self.addCleanup(output.stop)

    def test_verb_calls_a_session_method_with_host_or_guest_and_records_once(self):
        session = FakeSession()
        registered(session)
        self.assertEqual(mcp_tools.TOOLS["verb"](name="swing", args={"instance": "guest", "times": 2}),
                         {"ok": True, "result": {"crossed": False}})
        self.assertEqual(session.calls, [("client", 2)])
        self.assertEqual(session.recorded, ["verb"])
        self.assertFalse(mcp_tools.TOOLS["verb"](name="_private")["ok"])
        self.assertEqual(mcp_tools.TOOLS["verbs"](match="swing")["verbs"], ["swing(instance, times): Swings."])

    def test_a_big_result_goes_to_a_file_with_its_outline(self):
        record = {"name": "Prisoner", "level": 1, "tints": [{"name": "x" * 100}] * 40}
        shown = mcp_tools._jsonable(record)
        self.assertEqual(shown["outline"], {"name": "Prisoner", "level": 1, "tints": "<list, 40>"})
        self.assertEqual(json.loads(Path(shown["file"]).read_text()), record)
        self.assertEqual(mcp_tools._jsonable({"small": 1}), {"small": 1})
        first, second = mcp_tools._jsonable({"data": "a" * 4000}), mcp_tools._jsonable({"data": "b" * 4000})
        self.assertNotEqual(first["file"], second["file"])
        self.assertEqual(json.loads(Path(first["file"]).read_text()), {"data": "a" * 4000})

    def test_rounds_gives_a_line_each_records_itself_only_and_stops_at_until(self):
        session = FakeSession()
        registered(session)
        result = mcp_tools.TOOLS["rounds"](call="swing", count=10, until="crossed.: true")
        self.assertEqual(result["hit"], 3)
        self.assertEqual([line.split()[1] for line in result["lines"]], ["ok", "ok", "FAIL", "ok"])
        self.assertIn("missed", result["lines"][2])
        self.assertEqual(len(session.calls), 4)
        self.assertEqual(session.recorded, ["rounds"])
        self.assertEqual(len(Path(result["file"]).read_text().splitlines()), 4)

    def test_an_unexpected_error_comes_back_with_where_and_the_server_stays_up(self):
        session = FakeSession()
        registered(session)
        result = mcp_tools.TOOLS["verb"](name="swing", args={"wrong": 1})
        self.assertFalse(result["ok"])
        self.assertIn("TypeError", result["error"])
        self.assertTrue(result["where"])

    def test_log_reads_its_end_first_then_only_new_lines(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "tp_client.log"
            path.write_text("".join(f"[2026-11-04 10:00:0{i}.000] [info] line {i}\n" for i in range(5)))
            registered(FakeSession(path))
            first = mcp_tools.TOOLS["log"](pattern="line [13]")
            self.assertEqual(first["lines"], ["[2026-11-04 10:00:01.000] [info] line 1", "[2026-11-04 10:00:03.000] [info] line 3"])
            with path.open("a") as file:
                file.write("[2026-11-04 10:00:06.000] [warn] line 6\n")
            self.assertEqual(mcp_tools.TOOLS["log"]()["lines"], ["[2026-11-04 10:00:06.000] [warn] line 6"])
            self.assertEqual(mcp_tools.TOOLS["log"]()["lines"], [])
            self.assertEqual(mcp_tools.TOOLS["log"](since="all")["matched"], 6)


class Trace(unittest.TestCase):
    def entry(self, time, kind, who="player", game="", **fields):
        return {"time": time, "kind": kind, "who": who, "game": game, "f": 1, **fields}

    def test_lines_leave_out_noise_positions_and_unchanged_states_and_count_from_the_origin(self):
        entries = [
            self.entry(1.0, "graph", event="weaponSwing"),
            self.entry(9.0, "graph", event="FootLeft"),
            self.entry(9.1, "pos", pos=[0, 0, 0]),
            self.entry(10.0, "action", event="pa_KillMoveA", action=0x1234),
            self.entry(10.1, "state", state={"kill_move": True, "health": 5}),
            self.entry(10.2, "state", state={"kill_move": True, "health": 4}),
            self.entry(10.5, "graph", game="client", who="other", event="KillActor", project="Character"),
            self.entry(10.6, "graph", event="KillActor", project="FirstPerson"),
        ]
        shown = trace_lines(entries, origin="^pa_")
        self.assertEqual(shown["lines"], ["  0.000 host   player f1 action pa_KillMoveA 1234",
                                          "  0.100 host   player f1 state kill_move=True",
                                          "  0.500 client other f1 graph KillActor"])
        self.assertEqual(trace_lines(entries, who=["other"])["total"], 1)
        clips = [self.entry(10.0 + i / 10, "clips", clips=["Idle", "pa_X"], detail={"Idle": {}}) for i in range(3)]
        self.assertEqual(trace_lines(clips)["lines"], ["  0.000 host   player f1 clips Idle pa_X"])
        self.assertEqual(trace_lines(entries, origin="^pa_", grep="Kill", limit=1)["shown"], 1)


class NestedTraces(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        for setting in (patch("coop_harness.objects.TRACES", Path(folder.name)),
                        patch.dict(os.environ, COOP_TRACE_VIDEO="0")):
            setting.start()
            self.addCleanup(setting.stop)
        ctx = self.ctx = FakeSession(Path(folder.name) / "tp_client.log")
        ctx.host, ctx.guest = Mock(), Mock()
        ctx.game = {"": ctx.host, "client": ctx.guest}.__getitem__
        ctx.refresh_handles = Mock()
        ctx.resolve = lambda name, game: {("hero", "host"): 20, ("hero", "guest"): 77}[name, game]

    def test_a_trace_inside_another_shares_the_recorder_and_leaves_it_running(self):
        class Recorder:  # the harness's one anim_trace per game: start adds actors, every call takes what's new
            def __init__(self):
                self.pending, self.stopped, self.t = [], False, 0

            def record(self, actor, event):
                self.t += 1
                self.pending.append({"t": self.t * 1000, "f": self.t, "kind": "graph", "actor": actor, "event": event})

            def rpc(self, request, timeout=3.0):
                self.stopped = self.stopped or request.get("stop", False)
                taken, self.pending = self.pending, []
                return {"ok": True, "entries": taken}

        ctx, recorder = self.ctx, Recorder()
        ctx.host.rpc.side_effect = recorder.rpc
        with AnimTrace(ctx, "outer", {"": {0x14: "player"}}, video=False) as outer:
            recorder.record(0x14, "before")
            with AnimTrace(ctx, "inner", {"": {0x14: "me", 0x99: "other"}}, video=False) as inner:
                recorder.record(0x14, "during")
                recorder.record(0x99, "other's")
                inner.take()
            self.assertFalse(recorder.stopped, "the outer trace still records")
            recorder.record(0x14, "after")
            outer.take()
            self.assertEqual([e["event"] for e in outer.entries], ["before", "during", "after"])
            self.assertEqual([e["event"] for e in inner.entries], ["during", "other's"])
            self.assertEqual([e["who"] for e in inner.entries], ["me", "other"])
        self.assertTrue(recorder.stopped)
        self.assertEqual(ctx.OPEN_TRACES, [])

    def test_mcp_matches_graph_inputs_actions_and_outputs_across_both_games(self):
        ctx = self.ctx
        empty = dict(ok=True, entries=[])
        action = dict(kind="action", actor=20, t=1000000, f=5, event="pa_KillMoveA", action=0x1234, idle=0, target=0)
        taken = dict(kind="input", actor=20, t=1002000, f=5, event="Start", taken=True)
        refused = dict(taken, actor=77, t=1001000, f=7, taken=False)
        output = dict(kind="graph", actor=20, t=1003000, f=6, project="Character", event="KillActor", payload="victim")
        ctx.host.rpc.side_effect = [empty, dict(ok=True, entries=[action, taken]), dict(ok=True, entries=[output])]
        ctx.guest.rpc.side_effect = [empty, dict(ok=True, entries=[refused]), empty]
        state = registered(ctx)
        start = mcp_tools.TOOLS["trace_start"](["hero"], floats=["Speed"], ints=["iState"])
        self.assertTrue(start["ok"], start)
        trace = state["trace"]
        read = mcp_tools.TOOLS["trace_read"](kinds=["input"])
        self.assertTrue(read["ok"], read)
        self.assertEqual(read["total"], 2)
        self.assertIn("client hero f7 input Start (not taken)", read["lines"][0])
        self.assertIn("host   hero f5 input Start", read["lines"][1])
        self.assertNotIn("not taken", read["lines"][1])
        stop = mcp_tools.TOOLS["trace_stop"]()
        self.assertEqual(stop, dict(ok=True, dir=start["dir"], entries=4))
        self.assertIsNone(state["trace"])
        self.assertEqual(ctx.OPEN_TRACES, [])
        for game, actor in ((ctx.host, 20), (ctx.guest, 77)):
            request = dict(cmd="anim_trace", actors=[actor], bools=["bIsSynced"], floats=["Speed"], ints=["iState"])
            self.assertEqual(game.rpc.call_args_list, [
                call(request, timeout=10),
                call(dict(cmd="anim_trace"), timeout=10),
                call(dict(cmd="anim_trace", stop=True), timeout=10),
            ])
        event = trace.find("", "hero", "KillActor")
        self.assertEqual(trace.action_before(event)["action"], 0x1234)
        self.assertEqual(event["payload"], "victim")
        self.assertEqual(json.loads((trace.dir / "trace.json").read_text())["entries"], trace.entries)
        self.assertIn("KillActor (victim)", (trace.dir / "timeline.txt").read_text())

    def test_failed_guest_start_releases_only_its_own_recorders_and_keeps_the_first_error(self):
        ctx = self.ctx
        empty = dict(ok=True, entries=[])
        pending = dict(kind="graph", actor=20, event="Idle", t=1000, f=1)
        ctx.host.rpc.side_effect = [empty, empty, dict(ok=True, entries=[pending]), empty]
        ctx.guest.rpc.side_effect = [dict(ok=False, error="animation trace holder unavailable"),
                                     dict(ok=False, error="animation trace inactive")]
        state = registered(ctx)
        with AnimTrace(ctx, "outer", {"": {20: "hero"}}, video=False) as outer:
            result = mcp_tools.TOOLS["trace_start"](["hero"])
            self.assertEqual(result, dict(ok=False, failure="[client] anim_trace: animation trace holder unavailable"))
            self.assertIsNone(state["trace"])
            self.assertEqual(ctx.OPEN_TRACES, [outer])
            self.assertIsNotNone(outer.find("", "hero", "Idle"))
            ctx.host.rpc.assert_called_with({"cmd": "anim_trace", "stop": False}, timeout=10)
            ctx.guest.rpc.assert_called_with({"cmd": "anim_trace", "stop": True}, timeout=10)
        ctx.host.rpc.assert_called_with({"cmd": "anim_trace", "stop": True}, timeout=10)
        self.assertEqual(ctx.OPEN_TRACES, [])


class Handles(unittest.TestCase):
    def test_player_handles_follow_a_new_copy_after_a_respawn(self):
        from coop_harness.actions.repro import ReproActions
        ctx = unittest.mock.MagicMock()
        ctx.REPRO_HANDLES = {"host_player": {"host": 0x14, "guest": 0xFF000832}}
        ctx.handles.side_effect = lambda: ctx.REPRO_HANDLES
        ctx.worlds.return_value = ({}, {})
        ctx.player_copy.side_effect = lambda game: 0xFF00084D if game == "client" else 0xFF000835
        ctx.name_players.side_effect = lambda worlds=None: ReproActions.name_players(ctx, worlds)
        ctx.name_handle.side_effect = lambda name, ids: ctx.REPRO_HANDLES.__setitem__(name, ids)
        ReproActions.refresh_handles(ctx)
        self.assertEqual(ctx.REPRO_HANDLES["host_player"], {"host": 0x14, "guest": 0xFF00084D})
        ReproActions.refresh_handles(ctx, ({"20": {}}, {"20": {}, "123": {"player": True}}))
        self.assertEqual(ctx.REPRO_HANDLES["host_player"], {"host": 0x14, "guest": 123})
        self.assertEqual(ctx.REPRO_HANDLES["guest_player"], {"guest": 0x14, "host": None})
        self.assertEqual(ctx.player_copy.call_count, 2)


class Stays(unittest.TestCase):
    def ctx(self, rows):
        from coop_harness.runtime import Runtime
        ctx = unittest.mock.MagicMock()
        ctx.wait_for = lambda *args, **kw: Runtime.wait_for(ctx, *args, **kw)
        ctx.failure.side_effect = lambda text: TestFailure(text)
        ctx.resolve.return_value = 20
        ctx.worlds.side_effect = lambda **kw: ({"20": rows.pop(0) if len(rows) > 1 else rows[0]}, {"20": {}})
        return ctx

    def test_stays_fails_when_the_field_changes_inside_the_window_and_actor_does_not(self):
        from coop_harness.actions.repro import ReproActions
        alive, dead = {"state": {"dead": False}}, {"state": {"dead": True}}
        with patch("coop_harness.actions.repro.time.sleep"):
            with self.assertRaisesRegex(TestFailure, "became .*True"):
                ReproActions.expect_actor(self.ctx([alive, alive, dead, alive]), "p", "state.dead", "host", False, 1.0, stays=True)
            self.assertEqual(ReproActions.expect_actor(self.ctx([dead, alive]), "p", "state.dead", "host", False, 1.0),
                             {"state.dead": {"host": False}})


class Clock:
    """time.monotonic and time.sleep for repro: sleeping moves the clock."""

    def __init__(self):
        self.now = 0.0

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class StaysBoundaries(unittest.TestCase):
    def run_stays(self, dead_from, seconds):
        from coop_harness.actions.repro import ReproActions
        clock, ctx = Clock(), unittest.mock.MagicMock()
        ctx.failure.side_effect = lambda text: TestFailure(text)
        ctx.resolve.return_value = 20
        ctx.worlds.side_effect = lambda **kw: ({"20": {"state": {"dead": clock.now >= dead_from}}}, {"20": {}})
        with patch("coop_harness.actions.repro.time", clock):
            return ReproActions.expect_actor(ctx, "p", "state.dead", "host", False, seconds, stays=True)

    def test_a_change_just_before_the_deadline_fails(self):
        with self.assertRaisesRegex(TestFailure, "became"):
            self.run_stays(dead_from=0.9, seconds=1.0)

    def test_a_change_at_the_deadline_fails(self):
        with self.assertRaisesRegex(TestFailure, "became"):
            self.run_stays(dead_from=1.0, seconds=1.0)

    def test_zero_seconds_checks_the_one_reading(self):
        with self.assertRaisesRegex(TestFailure, "became"):
            self.run_stays(dead_from=0.0, seconds=0.0)
        self.assertEqual(self.run_stays(dead_from=5.0, seconds=0.0), {"state.dead": {"host": False}})

    def test_holding_all_through_passes(self):
        self.assertEqual(self.run_stays(dead_from=5.0, seconds=1.0), {"state.dead": {"host": False}})


class Checkpoints(unittest.TestCase):
    """checkpoint/retry on a scripted session: the order of what they wait for."""

    def ctx(self):
        from coop_harness.actions.repro import ReproActions
        ctx, steps = unittest.mock.MagicMock(), []
        ctx.failure.side_effect = lambda text: TestFailure(text)
        ctx.save_game.side_effect = lambda instance, name: steps.append(("save", instance, name)) or Path(f"/saves/{name}.ess")
        ctx.saves_written.side_effect = lambda path: (lambda: steps.append(("written", path.name)) or True)
        ctx.console_on.side_effect = lambda instance, line: steps.append(("console", instance, line))
        events = {"": [{"kind": "game_loaded", "seq": 0}], "client": []}  # a load from before the retry
        ctx.engine_events.side_effect = lambda game, since=0: ([e for e in events[game] if e["seq"] >= since],
                                                               len(events[game]))
        def wait_for(description, predicate, timeout, **kwargs):
            steps.append(("wait", description))
            if "load the checkpoint" in description:
                self.assertFalse(predicate(), "a load from before the retry counts")
                events[""].append({"kind": "game_loaded", "seq": 1})
                self.assertFalse(predicate(), "the host's load alone is enough")
                events["client"].append({"kind": "game_loaded", "seq": 0})
            if not predicate():
                raise TestFailure(f"never: {description}")
        ctx.wait_for.side_effect = wait_for
        ctx.both_see_each_other.side_effect = lambda: steps.append(("see",)) or True
        ctx.takes_input.side_effect = lambda game: True
        ctx.refresh_handles.side_effect = lambda: steps.append(("refresh",))
        ctx.checkpoint.side_effect = lambda name="mcp-checkpoint": ReproActions.checkpoint(ctx, name)
        ctx.load_party.side_effect = lambda save, label=None: ReproActions.load_party(ctx, save, label)
        return ctx, steps, ReproActions

    def test_retry_without_a_checkpoint_fails(self):
        ctx, _, actions = self.ctx()
        del ctx.REPRO_CHECKPOINT
        with self.assertRaisesRegex(TestFailure, "no checkpoint"):
            actions.retry(ctx)

    def test_the_checkpoint_counts_once_its_save_and_co_save_are_written(self):
        ctx, steps, actions = self.ctx()
        del ctx.REPRO_CHECKPOINT
        ctx.wait_for.side_effect = lambda description, predicate, timeout, **kwargs: (
            steps.append(("checked", hasattr(ctx, "REPRO_CHECKPOINT"))), predicate())
        actions.checkpoint(ctx, "here")
        self.assertEqual(steps[:3], [("save", "", "here"), ("checked", False), ("written", "here.ess")])
        self.assertEqual(ctx.REPRO_CHECKPOINT, "here")

    def test_retry_waits_for_both_loads_then_both_players_then_refreshes(self):
        ctx, steps, actions = self.ctx()
        ctx.REPRO_CHECKPOINT = "here"
        actions.retry(ctx)
        self.assertEqual(steps[0], ("console", "", "load here"))
        self.assertEqual([step for step in steps if step[0] in ("wait", "refresh")][-1], ("refresh",))
        waits = [step[1] for step in steps if step[0] == "wait"]
        self.assertEqual(waits, ["both games load the checkpoint here", "each game shows the other player again",
                                 "both games take input"])


class Export(unittest.TestCase):
    def test_a_verb_exports_as_its_call_and_rounds_as_a_loop(self):
        self.assertEqual(repro._line("verb", {"name": "kill_move_exchange", "args": {"instance": "guest", "n": 2}}),
                         "ctx.kill_move_exchange(instance='client', n=2)")
        self.assertEqual(repro._line("kill_move_exchange", {"first": "guest"}),
                         "ctx.kill_move_exchange({g: ctx.other_player(ctx.actors_on(g)) for g in ('', 'client')}, 'client')")
        self.assertEqual(repro._line("rounds", {"call": "swing", "args": {"times": 1}, "count": 5, "reset": "use",
                                                "reset_args": {"game": "host", "target": "door"}}),
                         "for _ in range(5):\n    ctx.use('', 'door')\n    ctx.swing(times=1)")
        self.assertIsNone(repro._line("rounds", {"call": "observe", "args": {"names": ["x"]}}))

    def test_a_fight_exports_its_swings_and_whether_it_kills(self):
        self.assertEqual(repro._line("fight", {"game": "guest", "target": "lydia", "hits": 8, "until_dead": False}),
                         "ctx.fight('client', 'lydia', 8, False)")
        self.assertEqual(repro._line("fight", {"game": "host", "target": "wolf"}), "ctx.fight('', 'wolf', 30, True)")

    def test_the_scenario_is_stamped_with_its_session_and_loops_are_indented(self):
        entries = [{"tool": "rounds", "args": {"call": "swing", "count": 2}, "ok": True}]
        text = repro.export_scenario(entries, "x", "Doc.", ["recorded"], recorded="20261104-x.jsonl")
        self.assertIn("# recorded: 20261104-x.jsonl, 1 calls", text)
        self.assertIn("        for _ in range(2):\n            ctx.swing()\n", text)
        compile(text, "x.py", "exec")

    def test_rounds_replays_the_rounds_it_ran_and_a_failing_expect_verb_stays(self):
        entries = [{"tool": "rounds", "args": {"call": "swing", "count": 10, "until": "open"}, "ok": True,
                    "result": {"ok": True, "lines": ["0 ok {}"], "hit": 0, "ran": 1}},
                   {"tool": "verb", "args": {"name": "expect", "args": {"name": "door", "check": "agree"}}, "ok": False},
                   {"tool": "verb", "args": {"name": "swing", "args": {}}, "ok": False}]
        text = repro.export_scenario(entries, "x", "Doc.", ["recorded"])
        self.assertIn("for _ in range(1):", text)
        self.assertIn("ctx.expect(name='door', check='agree')", text)
        self.assertEqual(text.count("ctx.swing()"), 1, "a failed verb that is not a check is left out")

    def test_a_failed_pick_lock_stays_by_its_tool_and_through_verb(self):
        entries = [{"tool": "pick_lock", "args": {"game": "guest", "target": "door"}, "ok": False},
                   {"tool": "verb", "args": {"name": "pick_lock", "args": {"instance": "host", "target": "door"}}, "ok": False}]
        text = repro.export_scenario(entries, "x", "Doc.", ["recorded"])
        self.assertIn("ctx.pick_lock('client', 'door')", text)
        self.assertIn("ctx.pick_lock(instance='', target='door')", text)

    def test_a_scenario_using_the_players_handles_names_them_first(self):
        entries = [{"tool": "expect", "args": {"name": "guest_player", "check": "stays", "field": "state.dead", "value": False}, "ok": False}]
        self.assertIn("try:\n        ctx.name_players()\n        ctx.expect('guest_player'", repro.export_scenario(entries, "x", "D.", []))

    def test_every_tool_replays_or_is_known_to_only_look(self):
        samples = {"game": "host", "target": "t", "name": "n", "check": "agree", "spec": {}, "frames": 1, "line": "x",
                   "request": {"cmd": "act"}, "key": "w", "item": "1", "step": {}, "save": "s", "command": "c", "call": "use",
                   "x": 0.0, "y": 0.0, "lanes": [{"call": "use", "args": {"game": "host", "target": "t"}}]}
        for name in mcp_tools.TOOLS:
            with self.subTest(tool=name):
                self.assertTrue(name in repro.LOOKS or repro._line(name, {**samples, "args": {}}) is not None,
                                f"{name}: give it a scenario line (repro._line) or list it in repro.LOOKS")


class LineCtx(TogetherActions):
    """line_delay over a small loopback: `lo` is its queue ({"root", band: delay, pair: its filters}), as tc keeps it."""

    def __init__(self, lo=None, pair=1, port=47312):
        self.lo, self.pair, self.refuse, self.calls = {} if lo is None else lo, pair, None, []
        self.session_port = Mock(return_value=port)

    def failure(self, text):
        return TestFailure(text)

    @contextlib.contextmanager
    def shared_setup(self, name):
        yield

    def delay(self, *args, **kwargs):
        with patch.object(together, "PAIR", self.pair):
            self.line_delay(*args, **kwargs)

    def check(self):
        with patch.object(together, "PAIR", self.pair):
            self.check_line_delay()

    def sudo(self, *command):
        self.calls.append(command)
        ok, after = True, lambda word: command[command.index(word) + 1]
        if "lo" not in command:
            return Mock(returncode=0, stderr="", stdout="")
        if "show" in command:
            lines = ["qdisc prio 1: root refcnt 2 bands 5"] if "root" in self.lo else ["qdisc noqueue 0: root refcnt 2"]
            lines += [f"qdisc netem {10 * int(band[2:])}: parent {band} delay {delay}"
                      for band, delay in self.lo.items() if str(band).startswith("1:")]
            return Mock(returncode=0, stderr="", stdout="\n".join(lines))
        if "filter" in command:
            key = int(after("prio"))
            if "del" in command:
                ok = self.lo.pop(key, None) is not None
            elif self.refuse in command:
                return Mock(returncode=2, stderr="filter refused", stdout="")
            else:
                direction = "dport" if "dport" in command else "sport"
                self.lo[key] = [*self.lo.get(key, []), (direction, after(direction), after("flowid"))]
        elif "root" in command:
            ok = ("root" in self.lo) == ("del" in command)
            if "del" in command:
                self.lo.clear()
            else:
                self.lo["root"] = True
        elif "del" in command:
            ok = self.lo.pop(after("parent"), None) is not None
        else:
            ok = "root" in self.lo
            self.lo[after("parent")] = after("delay")
        return Mock(returncode=0 if ok else 2, stderr="", stdout="")


class Together(unittest.TestCase):
    """Both players at once: lanes from one moment, the first input scheduled in its game, the export."""

    class Ctx(TogetherActions):
        def failure(self, text):
            return TestFailure(text)

    def test_lanes_start_together_and_a_failure_waits_for_every_lane(self):
        started, ctx = [], self.Ctx()

        def lane(fails):
            def run():
                started.append(time.monotonic())
                if fails:
                    raise TestFailure("refused")
                time.sleep(0.05)
                return "done"
            return run
        with self.assertRaisesRegex(TestFailure, "lane 0: refused"):
            ctx.together([lane(True), lane(False)], sync="start", lead=0.05)
        self.assertEqual(len(started), 2)
        self.assertLess(abs(started[0] - started[1]), 0.02)
        outcomes = ctx.together([lane(False), lane(False)], sync="start", lead=0.01)
        self.assertEqual([o["result"] for o in outcomes], ["done", "done"])

    def test_only_a_lanes_first_input_waits_for_the_moment(self):
        game, sent = game_module.Game("client"), []

        def fake_rpc(request, timeout):
            sent.append(request)
            match request["cmd"]:
                case "clock":
                    return {"ok": True, "now_ms": 1000.0 + time.monotonic() * 1000.0, "frame": 7}
                case "scheduled":
                    return {"ok": True, "done": True, "frame": 9, "late_ms": 0.4, "result": {"ok": True}}
            return {"ok": True, "queued": 3} if "at" in request else {"ok": True}
        with patch.object(game, "_rpc", side_effect=fake_rpc), \
             patch.object(game_module, "SCHEDULE", threading.local()) as schedule:
            schedule.at = time.monotonic() + 0.1
            self.assertEqual(game.rpc({"cmd": "key", "scan": 18, "down": True}), {"ok": True})
            game.rpc({"cmd": "key", "scan": 18, "down": False})
            self.assertEqual(schedule.landed, {"game": "client", "frame": 9, "late_ms": 0.4})
        keys = [r for r in sent if r["cmd"] == "key"]
        self.assertIn("at", keys[0])
        self.assertNotIn("at", keys[1])

    @unittest.skipIf(game_module.WINDOWS, "netem and the duo lock are Linux only")
    def test_line_delay_needs_the_duo(self):
        ctx = LineCtx()
        with patch.object(game_module, "FRONTS", set()), patch.dict(os.environ, {game_module.FREE_ENV: ""}), \
                patch("coop_harness.duo_lock.holds_duo", return_value=False):
            with self.assertRaisesRegex(TestFailure, "holds no duo"):
                ctx.line_delay(40)
        ctx.session_port.assert_not_called()
        self.assertEqual(ctx.calls, [], "no netem change without the duo")
        with patch.object(game_module, "FRONTS", set()), patch.dict(os.environ, {game_module.FREE_ENV: ""}), \
                patch("coop_harness.duo_lock.holds_duo", return_value=True):
            ctx.line_delay(40)
            filters = [command for command in ctx.calls if "filter" in command and "add" in command]
            ctx.line_delay(0)  # cleanup must also work after the world closes
        ctx.session_port.assert_called_once_with()
        self.assertEqual(len(filters), 2)
        for direction, command in zip(("dport", "sport"), filters):
            self.assertEqual(command[command.index(direction) + 1], "47312")
            self.assertIn("match ip protocol 17 0xff", " ".join(command))
        self.assertEqual((ctx.LINE_DELAY, ctx.lo), (0, {}))
        self.assertFalse([command for command in ctx.calls if "coop2-host" in command],
                         "both games meet on the loopback: the link carries only commands, the other pair's too")

    @unittest.skipIf(game_module.WINDOWS, "netem and the duo lock are Linux only")
    def test_each_pair_delays_only_its_own_line(self):
        lo = {}
        first, second = LineCtx(lo, 1, 5001), LineCtx(lo, 2, 5002)
        with patch.object(game_module, "check_duo_held"):
            first.delay(40)
            second.delay(150)
            self.assertEqual({part: lo[part] for part in ("1:4", "1:5")}, {"1:4": "40ms", "1:5": "150ms"})
            self.assertEqual((lo[1], lo[2]), ([("dport", "5001", "1:4"), ("sport", "5001", "1:4")],
                                              [("dport", "5002", "1:5"), ("sport", "5002", "1:5")]))
            first.delay(0)  # as pair 1's next boot does too
            second.check()
            self.assertEqual(sorted(map(str, lo)), ["1:5", "2", "root"])
            second.delay(0)
        self.assertEqual(lo, {}, "the last one leaves the loopback as it was")

    @unittest.skipIf(game_module.WINDOWS, "netem and the duo lock are Linux only")
    def test_a_delay_an_older_checkout_wiped_is_noticed(self):
        ctx = LineCtx()
        with patch.object(game_module, "check_duo_held"):
            ctx.delay(40)
            ctx.check()
            ctx.lo.clear()  # its boot deletes the loopback's whole queue
            with self.assertRaisesRegex(Inconclusive, "another checkout"):
                ctx.check()

    @unittest.skipIf(game_module.WINDOWS, "netem and the duo lock are Linux only")
    def test_line_delay_rolls_back_its_own_parts_when_the_last_filter_fails(self):
        lo = {}
        other, ctx = LineCtx(lo, 2, 5002), LineCtx(lo, 1, 5001)
        ctx.refuse = "sport"
        with patch.object(game_module, "check_duo_held") as held:
            other.delay(150)
            before = dict(lo)
            with self.assertRaisesRegex(TestFailure, "filter refused"):
                ctx.delay(40, jitter_ms=5)
        held.assert_called_with({"cmd": "line_delay"})
        self.assertEqual(lo, before)
        self.assertEqual(ctx.LINE_DELAY, 0)

    @unittest.skipIf(game_module.WINDOWS, "netem and the duo lock are Linux only")
    def test_a_guest_on_its_own_steam_has_the_link_delayed_too(self):
        ctx = LineCtx()
        with patch.object(game_module, "check_duo_held"), patch.object(together, "CLIENT_USER", "coop2"):
            ctx.line_delay(40)
            added = [command[-5:] for command in ctx.calls if "root" in command and "netem" in command]
            ctx.line_delay(0)
        self.assertEqual(added, [(device, "root", "netem", "delay", "40ms") for device in ("coop2-host", "coop2-ns")])

    def test_together_exports_its_lanes(self):
        line = repro._line("together", {"lanes": [{"call": "verb", "args": {"name": "dialogue_press", "args": {"instance": "guest"}}},
                                                   {"call": "dialogue_highlight", "args": {"instance": "host", "index": 2}}],
                                        "sync": "frame"})
        self.assertEqual(line, "ctx.together([\n    lambda: ctx.dialogue_press(instance='client'),\n"
                               "    lambda: ctx.dialogue_highlight(instance='', index=2),\n], sync='frame')")


class Profile(unittest.TestCase):
    """The profile tool returns this call's folder, never an earlier run's."""

    def run_profile(self, behaviour):
        session = FakeSession()
        session.command_profile = lambda args: behaviour(session)
        registered(session)
        return mcp_tools.TOOLS["profile"]()

    def test_a_failure_before_the_window_is_its_own(self):
        def preflight(session):
            raise TestFailure("host game is not running")
        self.assertEqual(self.run_profile(preflight), {"ok": False, "failure": "host game is not running"})

    def test_over_budget_gives_this_runs_summary(self):
        with tempfile.TemporaryDirectory() as folder:
            def over(session):
                session.profile_run = Path(folder)
                (Path(folder) / "summary.md").write_text("# this run")
                raise TestFailure("over the frame-time budget: host p95")
            result = self.run_profile(over)
        self.assertEqual((result["ok"], result["folder"], result["summary"]), (False, folder, "# this run"))


@unittest.skipIf(game_module.WINDOWS, "no duo lock on Windows")
class DuoRefusal(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.home = Path(self.folder.name)
        self.token = Token(self.home / "duo-tokens")
        self.environment = patch.dict(os.environ, {"COOP_DUO_HOME": str(self.home)})
        self.environment.start()
        pair = patch.object(game_module, "PAIR", 1)  # hold() writes pair 1's state, whatever this checkout uses
        pair.start()
        self.addCleanup(pair.stop)
        os.environ.pop(game_module.FREE_ENV, None)

    def tearDown(self):
        self.environment.stop()
        self.token.close()
        self.folder.cleanup()

    def hold(self, pid, joined=()):
        holder = {"pid": pid, "token": str(self.token.path), "joined": [{"pid": p, "token": str(self.token.path)} for p in joined]}
        (self.home / "duo.json").write_text(json.dumps({"holder": holder, "queue": []}))

    def test_the_holder_its_joined_and_their_children_hold_it(self):
        self.hold(os.getpid())
        self.assertTrue(holds_duo(self.home))
        self.hold(1, joined=[os.getppid()])
        self.assertTrue(holds_duo(self.home))
        self.hold(1)
        self.assertFalse(holds_duo(self.home))
        self.hold(os.getpid())
        self.token.close()
        self.assertFalse(holds_duo(self.home), "a dead token holds nothing")

    @unittest.skipIf(game_module.WINDOWS, "no duo lock on Windows")
    def test_a_bare_session_may_read_but_not_drive_without_the_duo(self):
        self.hold(1)
        with patch.object(game_module, "FRONTS", set()):
            with self.assertRaisesRegex(TestFailure, "skyrim-coop MCP"):
                game_module.check_duo_held({"cmd": "input"})
            game_module.check_duo_held({"cmd": "status"})
            with patch.dict(os.environ, {game_module.FREE_ENV: "1"}):
                game_module.check_duo_held({"cmd": "input"})
            self.hold(os.getpid())
            game_module.check_duo_held({"cmd": "input"})
        self.hold(1)
        with patch.object(game_module, "FRONTS", {"coop_test.py"}):
            game_module.check_duo_held({"cmd": "input"})


    @unittest.skipIf(game_module.WINDOWS, "no duo lock on Windows")
    def test_losing_the_hold_refuses_the_next_command_at_once(self):
        with patch.object(game_module, "FRONTS", set()):
            self.hold(os.getpid())
            game_module.check_duo_held({"cmd": "input"})
            (self.home / "duo.json").write_text(json.dumps({"holder": None, "queue": []}))
            with self.assertRaises(TestFailure):
                game_module.check_duo_held({"cmd": "input"})

    @unittest.skipIf(game_module.WINDOWS, "no duo lock on Windows")
    def test_diagnostic_reads_pass_and_reads_that_set_do_not(self):
        self.hold(1)
        with patch.object(game_module, "FRONTS", set()):
            for command in ("quest", "graph_bool", "anim_trace", "gait", "perf", "global", "skill", "info_said",
                            "script_var", "trainings"):
                game_module.check_duo_held({"cmd": command})
            for request in ({"cmd": "script_var", "value": 1}, {"cmd": "trainings", "set": 2},
                            {"cmd": "info_said", "said": False}, {"cmd": "activate_watch", "refs": [20]},
                            {"cmd": "activate_watch", "stop": True}, {"cmd": "clip_loads", "hold": True},
                            {"cmd": "clip_loads", "hold": False}):
                with self.subTest(request=request), self.assertRaisesRegex(TestFailure, "holds no duo"):
                    game_module.check_duo_held(request)


class Reload(unittest.TestCase):
    def test_reload_keeps_the_session_and_an_import_error_keeps_the_old_code(self):
        try:
            import mcp  # noqa: F401
        except ImportError:
            self.skipTest("the mcp package is not installed")
        script = r'''
import importlib, importlib.util, sys
spec = importlib.util.spec_from_file_location("coop_mcp", sys.argv[1])
server = importlib.util.module_from_spec(spec)
spec.loader.exec_module(server)
session = server.state["session"]
assert session._loaded_harness is not None, "the first session records the harness it loaded"
session._loaded_harness = ("before-reload", False)
session.REPRO_HANDLES = {"lydia": {"host": 1}}
before = type(session)
added, removed = server.reload_harness()
assert session._loaded_harness != ("before-reload", False), "a reload records the code it loaded"
assert type(session) is not before and type(session).__name__ == "Session", "moved onto the new class"
assert session.handles() == {"lydia": {"host": 1}}, "state kept"
assert (added, removed) == ([], []) and "verb" in server.tools
import coop_harness.errors, coop_harness.duo_lock
kept = sys.modules["coop_harness"]
real = importlib.import_module
importlib.import_module = lambda name: (_ for _ in ()).throw(SyntaxError("broken")) if name.endswith("mcp_tools") else real(name)
try:
    server.reload_harness()
    raise AssertionError("the broken import passed")
except SyntaxError:
    pass
assert sys.modules["coop_harness"] is kept, "the old code stays"
count = len(server.tools)
def schema_fails(name):  # imports fine, then its registration fails (a tool FastMCP can't describe)
    module = real(name)
    if name.endswith("mcp_tools"):
        module.register = lambda srv, state: (_ for _ in ()).throw(TypeError("bad schema"))
    return module
importlib.import_module = schema_fails
try:
    server.reload_harness()
    raise AssertionError("the bad registration passed")
except TypeError:
    pass
importlib.import_module = real
import asyncio
listed = [tool.name for tool in asyncio.run(server.server.list_tools())]
assert len(server.tools) == count and "duo_stop" in listed, "the old tools stay registered"
assert sys.modules["coop_harness"] is kept
print("reload ok", file=sys.stderr)
'''
        done = subprocess.run([sys.executable, "-c", script, str(Path(__file__).resolve().parent / "coop_mcp.py")],
                              capture_output=True, text=True, timeout=60, stdin=subprocess.DEVNULL)
        self.assertEqual(done.returncode, 0, done.stderr[-2000:])
        self.assertIn("reload ok", done.stderr)


class ScenarioOrigins(unittest.TestCase):
    def test_each_scenario_needs_a_recording_or_a_reason(self):
        source = "def run(ctx):\n    door = open_door(ctx)\n    door.expect_both_players()\n"
        for stamp in ("# recorded: 1-x.jsonl, 3 calls", "# hand-written: a feature"):
            self.assertEqual(list(check_scenarios.source_problems(stamp + "\n" + source)), [])
        for stamp in ("", "# recorded: unknown", "# hand-written: "):
            self.assertEqual(list(check_scenarios.source_problems(stamp + "\n" + source)),
                             ["missing recording or hand-written reason"])

    def test_one_line_wrappers_and_raw_calls_cannot_replace_the_story(self):
        for code in ("old_flow(ctx)", "ctx.rpc()", "time.sleep(1)", "start(ctx)\n    until(ctx, ready)",
                     "from ..recorded import old", "with world(ctx) as game:\n        game.press(0x1234)"):
            with self.subTest(code=code):
                source = "# hand-written: regression\ndef run(ctx):\n    " + code
                self.assertTrue(list(check_scenarios.source_problems(source)))

    def test_audit_guards_the_whole_ledger_and_new_registrations(self):
        approved = {"old": ("cut", "", "", set())}
        row = dict(source="old", decision="cut", feature="", destination="", gate_after="", observations="obsolete")
        check = check_scenarios.ledger_problems
        self.assertFalse(list(check({}, [row], approved)))
        for rows in ([], [row, row], [dict(row, decision="merge")], [dict(row, observations="")]):
            self.assertTrue(list(check({}, rows, approved)))
        self.assertEqual(list(check({"new": Mock()}, [row], approved)), ["new: unapproved registration"])

    def test_changing_both_the_ledger_and_a_tag_cannot_override_a_gate_decision(self):
        review = "### Items (1)\n- **`take`** (gate today): keep, matrix suite, off the gate. Today: pick up a cup."
        approved = dict(check_scenarios.decisions(review))
        flow = Mock(feature="items", tags={"gate", "matrix"})
        row = dict(source="take", decision="keep", destination="take", feature="items",
                   gate_after="gate", observations="cup", recordings="")
        errors = list(check_scenarios.ledger_problems({"take": flow}, [row], approved))
        self.assertEqual(len(errors), 2)
        row["gate_after"] = ""
        flow.tags.remove("gate")
        self.assertFalse(list(check_scenarios.ledger_problems({"take": flow}, [row], approved)))

    def test_checks_have_no_game_or_clock_dependencies(self):
        self.assertFalse(list(check_scenarios.check_problems("from . import Missing\nimport math, re")))
        for code in ("from ..actions import movement", "from ..math import point", "import time",
                     "from subprocess import run", "import math, pathlib"):
            with self.subTest(code=code):
                self.assertTrue(list(check_scenarios.check_problems(code)))

    def test_checks_read_values_without_loading_the_harness(self):
        for path in (check_scenarios.HARNESS / "checks").glob("*.py"):
            with self.subTest(path=path):
                self.assertEqual(list(check_scenarios.check_problems(path.read_text())), [])


class StageFrozen(unittest.TestCase):
    """stage's `frozen` reaches a placed NPC both ways, and the handle's frozen mark follows it."""

    class Ctx:
        def __init__(self):
            self.frozen = {}

        def name_players(self):
            pass

        def scene_spot(self, index=0):
            return [0.0, 0.0, 0.0]

        def stage_host_npc(self, npc, goal=None, frozen=True):
            self.frozen[npc] = frozen
            return npc + 1

        def freeze(self, instance, actor, frozen=True):
            self.frozen[actor] = frozen

        def name_handle(self, name, ids):
            pass

        def handles(self):
            return {}

    def test_restaged_thawed_speaker_is_not_marked_frozen(self):
        ctx = self.Ctx()
        repro.ReproActions.stage(ctx, {"npcs": [{"name": "arvel", "ref": "39655"}]})
        self.assertEqual(ctx.frozen[0x39655], True)
        self.assertIn("arvel", ctx.FROZEN_HANDLES)
        repro.ReproActions.stage(ctx, {"npcs": [{"name": "arvel", "ref": "39655", "frozen": False}]})
        self.assertEqual(ctx.frozen[0x39655], False)
        self.assertNotIn("arvel", ctx.FROZEN_HANDLES)


if __name__ == "__main__":
    unittest.main()
