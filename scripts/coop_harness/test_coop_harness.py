"""Harness controls, native save observations and file ownership, without running Skyrim."""
import ast
import io
import json
import re
import tempfile
import unittest
from contextlib import ExitStack, redirect_stderr
from pathlib import Path
from unittest.mock import Mock, patch

from . import controls, runner, runtime
from .actions import repro
from .actions.join import JoinActions
from .game import READ_COMMANDS, SCHEDULE
from .reporting import Reporting
from .scenarios import native_save, solo_save
from .runtime import Runtime
from .session import Session


class NativeSave(unittest.TestCase):
    def test_reload_needs_the_setting_in_both_native_and_party_state(self):
        self.ctx.difficulty = Mock(return_value=0)
        status = {"game": {"party_difficulty": 0}}
        self.ctx.player_command.side_effect = [status, status]
        native_save.require_difficulty(self.ctx, 0)
        for records in ([{}, status], [status, {}], [status, {"game": {"party_difficulty": 2}}]):
            self.ctx.player_command.side_effect = records
            with self.assertRaises(AssertionError):
                native_save.require_difficulty(self.ctx, 0)
        self.ctx.difficulty.return_value = 1
        self.ctx.player_command.side_effect = [status, status]
        with self.assertRaises(AssertionError):
            native_save.require_difficulty(self.ctx, 0)

    def test_a_guest_reset_to_the_host_or_a_missing_coordinate_cannot_prove_a_reload(self):
        positions = dict(host=[55, 3, 4], guest=[510, 45, -1])
        self.assertTrue(native_save.at_saved_places(positions, dict(positions, guest=[490, 40, 0])))
        for guest in (positions["host"], [510, 45], None, [510, 45, -105]):
            self.assertFalse(native_save.at_saved_places(positions, dict(positions, guest=guest)))

    def test_a_known_reload_must_use_verified_data_and_send_zero_world_bytes(self):
        counters = dict(ahead=1, ahead_bytes=48731, world_bytes=0, reused=True, retried=False)
        self.ctx.player_command.return_value = {"game": {"save_sync": counters}}
        native_save.require_reuse(self.ctx)
        for change in (dict(world_bytes=1), dict(world_bytes=False), dict(retried=True), dict(reused=1),
                       dict(ahead_bytes=None), dict(ahead=-1)):
            self.ctx.player_command.return_value = {"game": {"save_sync": dict(counters, **change)}}
            with self.assertRaises(AssertionError):
                native_save.require_reuse(self.ctx)

    def test_a_temporary_copy_cannot_come_back_as_a_local_actor(self):
        previous = dict(mode="copy", form=0xFF000830, handle=193, base_form=0xFF00082F)
        local = dict(previous, mode="local")
        self.assertEqual(native_save.same_spawn(previous, [local]), local)
        for change in (dict(handle=211), dict(form=0xFF000940), dict(base_form=0xFF000931), dict(mode="copy")):
            self.assertIsNone(native_save.same_spawn(previous, [dict(local, **change)]))

    def setUp(self):
        self.ctx = Reporting()
        self.ctx.wait_for = self.observe
        self.ctx.failure = AssertionError
        self.ctx.player_command = Mock()
        self.ctx.console_on = Mock()
        self.ctx.system_chat = Mock(return_value=[])
        self.ctx.saves_written = Mock()

    @staticmethod
    def observe(label, predicate, timeout, **kwargs):
        result = predicate()
        if not result:
            raise AssertionError(label)
        return result

    def test_old_world_split_party_and_unfinished_guest_do_not_count_as_a_reload(self):
        session = dict(world=82, world_ready=True, state="ready", transfer=True)
        host = dict(player_id=1, player=dict(has_3d=True), session=dict(session, transfer=False), line=dict(online=True))
        guest = dict(host, player_id=2, session=session)
        seen = dict(host=host, guest=guest)
        self.assertEqual(native_save.shared_world(seen, 81), 82)
        self.assertIsNone(native_save.shared_world(seen, 82))
        for bad in (dict(guest, player_id=3), dict(guest, player=2), dict(guest, player=None),
                    dict(guest, line=dict(online=False))):
            self.assertIsNone(native_save.shared_world(dict(host=host, guest=bad), 81))
        self.assertIsNone(native_save.shared_world(dict(host=dict(host, player_id=True), guest=guest), 81))
        for change in (dict(world=81), dict(transfer=False), dict(world_ready=False), dict(state="disconnected")):
            seen["guest"] = dict(guest, session=session | change)
            self.assertIsNone(native_save.shared_world(seen, 81))

    def test_host_records_must_identify_both_characters_and_match_exact_counts(self):
        host = dict(id=8, gold=140, level=1)
        guest = dict(id=9, gold=200, level=9)
        expected = dict(host=host, guest=guest)
        reply = dict(player=8, characters=[guest, host])
        self.ctx.player_command.return_value = reply
        self.assertEqual(native_save.expect_counts(self.ctx, expected, archive=True), expected)
        for rows in ([host], [host, host], [host, guest, guest], [host, dict(guest, gold=177)],
                     [host, dict(guest, level=1)], [host, dict(guest, id=10)]):
            self.ctx.player_command.return_value = dict(reply, characters=rows)
            with self.assertRaisesRegex(AssertionError, "host party records"):
                native_save.expect_counts(self.ctx, expected, archive=True)

    def test_load_needs_its_own_refusal_after_the_command(self):
        self.ctx.player_command.side_effect = [
            {"next": 73, "lines": []},
            {"next": 74, "lines": [{"text": "Save or load declined: Only the host saves"}]},
        ]
        with self.assertRaisesRegex(AssertionError, "Only the host loads"):
            native_save.refused(self.ctx, "load sample", "Only the host loads")
        self.ctx.player_command.assert_called_with("guest", {"cmd": "log_trail", "since": 73})
        self.ctx.console_on.assert_called_once_with("guest", "load sample")

    def test_refusal_needs_a_new_line_on_the_guest_only(self):
        reason = "Only the host saves"
        self.ctx.log_mark = Mock(return_value=3)
        self.ctx.expect_logged = Mock(return_value=reason)
        for guest, host, accepted in (([reason], [], False), ([reason, reason], [reason], False),
                                      ([reason, reason], [], True)):
            with self.subTest(guest=guest, host=host), patch.object(native_save, "log"):
                chats = {"client": [reason], "": []}
                self.ctx.system_chat.side_effect = chats.__getitem__
                self.ctx.console_on.side_effect = lambda *_: chats.update({"client": guest, "": host})
                if accepted:
                    native_save.refused(self.ctx, "save sample", reason)
                else:
                    with self.assertRaises(AssertionError):
                        native_save.refused(self.ctx, "save sample", reason)

    def test_redirected_native_save_folder_is_refused(self):
        with tempfile.TemporaryDirectory() as root:
            prefix = Path(root)
            path = prefix / "pfx/drive_c/users/steamuser/Saves/sample.ess"
            path.parent.mkdir(parents=True)
            self.ctx.game = Mock(return_value=Mock(prefix=prefix))
            self.ctx.save_file = Mock(return_value=path)
            self.ctx.player_command.return_value = {"path": "C:/Users/steamuser/Saves"}
            self.assertEqual(native_save.save_path(self.ctx, "host", "sample"), path)
            self.ctx.player_command.return_value = {"path": "D:/Saves"}
            with self.assertRaisesRegex(AssertionError, "expected Skyrim"):
                native_save.save_path(self.ctx, "host", "sample")

    def test_either_existing_half_in_either_folder_blocks_the_save(self):
        with tempfile.TemporaryDirectory() as root, ExitStack() as files:
            host, guest = self.paths(root)
            for path in (host, guest):
                for suffix in (".ess", ".SKSE"):
                    existing = path.with_suffix(suffix)
                    existing.write_bytes(b"keep")
                    with self.assertRaisesRegex(AssertionError, "unused save name"):
                        native_save.checkpoint(self.ctx, files, host, guest)
                    self.assertEqual(existing.read_bytes(), b"keep")
                    existing.unlink()
            self.ctx.console_on.assert_not_called()

    def test_copy_is_exclusive_and_cleanup_preserves_replacements(self):
        with tempfile.TemporaryDirectory() as root:
            host, guest = self.paths(root)

            def save(who, command):
                self.assertEqual((who, command), ("host", "save sample"))
                host.write_bytes(b"TESV_SAVEGAME")
                host.with_suffix(".skse").write_bytes(b"SKSE")

            self.ctx.console_on.side_effect = save
            self.ctx.saves_written.return_value = host.exists
            with ExitStack() as files:
                native_save.checkpoint(self.ctx, files, host, guest)
                self.assertEqual(guest.read_bytes(), host.read_bytes())
                self.assertEqual(guest.with_suffix(".skse").read_bytes(), b"SKSE")
                other = guest.with_name("another.ess")
                other.write_bytes(b"replacement")
                other.replace(guest)
            self.assertEqual(guest.read_bytes(), b"replacement")
            self.assertFalse(host.exists())
            self.assertFalse(host.with_suffix(".skse").exists())
            self.assertFalse(guest.with_suffix(".skse").exists())

            guest.unlink()

            def collision(*args):
                save(*args)
                guest.write_bytes(b"keep")

            self.ctx.console_on.side_effect = collision
            with ExitStack() as files, self.assertRaises(FileExistsError):
                native_save.checkpoint(self.ctx, files, host, guest)
            self.assertEqual(guest.read_bytes(), b"keep")

    def test_overwrite_checks_the_selected_pair_before_confirming_with_enter(self):
        actions = Mock()
        actions.wait_for = self.observe
        state = {"iCurrentState": 2, "SaveLoadListHolder.List_mc.entryList.length": 2}
        JoinActions.confirm_overwrite(actions, "", state.get, actions.check_pair)
        actions.check_pair.assert_called_once_with(2)
        actions.hold_key.assert_called_once_with("", "Return", 0.16)
        actions.hold_key.reset_mock()
        actions.check_pair.side_effect = AssertionError("Unowned save")
        with self.assertRaises(AssertionError):
            JoinActions.confirm_overwrite(actions, "", state.get, actions.check_pair)
        actions.hold_key.assert_not_called()

    def test_a_missing_heartbeat_while_joining_fails_only_after_the_game_process_exits(self):
        with tempfile.TemporaryDirectory() as root:
            game = Mock(control=Path(root), name="client")
            game.read_status.return_value = None
            self.ctx.game = Mock(return_value=game)
            self.ctx.prefix_processes = Mock(side_effect=[[4], []])

            def poll(label, ready, timeout, **kwargs):
                self.assertIsNone(ready())
                ready()

            self.ctx.wait_for = poll
            with self.assertRaisesRegex(AssertionError, "client.*exited"):
                Runtime.start_session(self.ctx, "join 19", _game=game)

    def test_solo_waits_for_the_load_fade_even_after_the_hud_returns(self):
        self.ctx.menus = Mock(return_value={"HUD Menu", "Fader Menu"})
        self.ctx.takes_input = Mock(return_value=False)
        self.assertFalse(solo_save.ready(self.ctx))
        self.ctx.menus.return_value = {"HUD Menu", "LoadWaitSpinner"}
        self.ctx.takes_input.return_value = True
        self.assertTrue(solo_save.ready(self.ctx))

    def test_journal_overwrite_requires_exactly_the_unchanged_pair_created_here(self):
        with tempfile.TemporaryDirectory() as root:
            save = Path(root) / "save.ess"
            pair = (save, save.with_suffix(".skse"))
            for path in pair:
                path.write_bytes(b"test")
            before = {path: path.stat() for path in pair}
            solo_save.verify_only_save(self.ctx, save, before, 2)
            for rows in (None, 1, 3):
                with self.assertRaises(AssertionError):
                    solo_save.verify_only_save(self.ctx, save, before, rows)
            other = Path(root) / "other.ess"
            other.touch()
            with self.assertRaises(AssertionError):
                solo_save.verify_only_save(self.ctx, save, before, 2)
            other.replace(save)
            with self.assertRaises(AssertionError):
                solo_save.verify_only_save(self.ctx, save, before, 2)

    def test_solo_rejects_any_refused_write_even_if_a_file_appeared(self):
        counts = {"busy": {"total": 0}, "missing_record": {"total": 0}}
        self.ctx.player_command.return_value = {"session": {"save_refusals": counts}, "line": {"online": False}}
        solo_save.refusals(self.ctx)
        counts["missing_record"]["total"] = 1
        with self.assertRaises(AssertionError):
            solo_save.refusals(self.ctx)

    @staticmethod
    def paths(root):
        paths = [Path(root, who, "sample.ess") for who in ("host", "guest")]
        for path in paths:
            path.parent.mkdir()
        return paths


HARNESS = Path(__file__).resolve().parents[2] / "Code/harness/TestHarness"


def native_commands():
    commands = set()
    for source in [HARNESS / "TestHarness.cpp", *(HARNESS / "Play").glob("*.cpp")]:
        commands.update(re.findall(r'\b(?:aCommand|command|aName)\s*[!=]=\s*"(\w+)"', source.read_text(encoding="utf-8")))
    return commands


def requested_commands(source):
    tree = ast.parse(source.read_text(encoding="utf-8"), filename=str(source))
    # The local line-delay ownership check takes a request-shaped argument but never sends it.
    local = {call.args[0] for call in ast.walk(tree) if isinstance(call, ast.Call) and call.args
             and isinstance(call.func, ast.Attribute) and call.func.attr == "check_duo_held"}
    for node in ast.walk(tree):
        if isinstance(node, ast.Dict) and node not in local:
            for key, value in zip(node.keys, node.values):
                if isinstance(key, ast.Constant) and key.value == "cmd" and isinstance(value, ast.Constant):
                    yield value.value, node.lineno
        elif isinstance(node, ast.Call) and isinstance(node.func, ast.Name):
            if node.func.id == "dict" and node not in local:
                for arg in node.keywords:
                    if arg.arg == "cmd" and isinstance(arg.value, ast.Constant):
                        yield arg.value.value, node.lineno
            if node.func.id == "_session_sample" and len(node.args) >= 3 and isinstance(node.args[2], ast.Constant):
                yield node.args[2].value, node.lineno


class HarnessControls(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        for game in self.ctx.games:
            game._rpc = Mock()
        self.start = controls.mark(self.ctx)
        self.log = io.StringIO()
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(redirect_stderr(self.log))

    def test_dispatch_literals_have_a_native_policy(self):
        # No second command table in Python. A new literal in a dispatch group needs a native classification.
        commands = native_commands()
        self.assertIn("store", commands)
        # The crime action of the same name cannot serve ingredient and enchantment requests.
        self.assertIn("knowledge", commands)
        self.assertIn("knowledge", READ_COMMANDS)
        labels = set(re.findall(r'"(\w+)"', (HARNESS / "CommandUse.h").read_text(encoding="utf-8")))
        self.assertEqual(commands - labels, set())

    def test_harness_command_literals_have_native_dispatch(self):
        # A CommandUse label alone does not implement a command.
        folder = Path(__file__).resolve().parent
        commands = native_commands()
        missing = [f"{path.relative_to(folder)}:{line} {cmd}" for path in sorted(folder.rglob("*.py"))
                   if not path.name.startswith("test_") for cmd, line in requested_commands(path) if cmd not in commands]
        self.assertEqual(missing, [])

    def test_repro_menu_steps_verify_the_requested_game_and_report_refusal(self):
        ctx = self.ctx
        ctx.menu = Mock()
        ctx.run_step("@show Journal Menu", _game=ctx.guest)
        ctx.menu.assert_called_once_with("client", "Journal Menu", show=True)
        ctx.menu.side_effect = AssertionError("menu still open")
        with self.assertRaisesRegex(AssertionError, "menu still open"):
            ctx.run_step("@hide ContainerMenu", _game=ctx.host)
        ctx.menu.assert_called_with("", "ContainerMenu", show=False)
        for game in ctx.games:
            game._rpc.assert_not_called()

    def test_direct_and_wrapped_calls_preserve_the_reply_and_record_the_actual_route(self):
        host, guest = self.ctx.games
        read = dict(ok=True, harness=dict(route="observation", staging=False))
        staged = dict(ok=True, queued=True, harness=dict(route="fixture", staging=True))
        discarded = dict(staged, queued=False)
        host._rpc.side_effect = [read, staged, discarded]
        guest._rpc.return_value = dict(ok=False, error="not ready", harness=dict(route="engine", staging=True))
        self.assertIs(host.rpc({"cmd": "trainings"}), read)
        self.assertIs(host.rpc({"cmd": "store", "container": 77, "harness": read["harness"]}), staged)
        self.assertIs(self.ctx.player_command("", {"cmd": "store", "container": 0}), discarded)
        self.assertFalse(guest.rpc({"cmd": "papyrus_call", "player_action": True})["ok"])
        used = controls.evidence(self.ctx, self.start)
        self.assertEqual(used["observation"], 1)
        self.assertEqual(used["input"], 0)
        self.assertCountEqual(used["staging"], [
            dict(game="host", route="fixture", cmd="store", count=2, result="ok"),
            dict(game="client", route="engine", cmd="papyrus_call", count=1, result="refused")])
        self.assertIn("[staging] host store via fixture", self.log.getvalue())
        self.assertIn("client papyrus_call via engine (refused)", self.log.getvalue())
        self.assertNotIn("trainings", self.log.getvalue())

    def test_scheduled_delivery_keeps_input_identity_and_only_counts_submission_once(self):
        press = dict(route="input", staging=False)
        read = dict(route="observation", staging=False)
        self.ctx.host._rpc.side_effect = [dict(ok=True, queued=5, harness=press),
                                          dict(ok=True, done=False, harness=read),
                                          dict(ok=True, done=True, frame=12, late_ms=1, harness=read,
                                               result={"ok": False, "error": "world changed"})]
        with patch.multiple(SCHEDULE, create=True, at=0.0, offsets={"": 0}, landed=None):
            reply = self.ctx.host.rpc({"cmd": "key", "scan": 1})
        self.assertEqual(reply, {"ok": False, "error": "world changed", "harness": press})
        self.assertEqual(controls.evidence(self.ctx, self.start),
                         dict(input=1, observation=2, staging=[], unclassified=[]))

    def test_missing_or_old_replies_do_not_claim_a_read_and_a_file_write_only_claims_submission(self):
        game = self.ctx.guest
        game._rpc.side_effect = [None, {"ok": True}, {"ok": False, "harness": {"route": "unclassified"}}]
        self.ctx.wait_for = Mock(side_effect=TimeoutError)
        with patch.object(runtime, "atomic_write") as write, self.assertRaises(TimeoutError):
            self.ctx.run_console("private", _game=game)
        self.assertEqual(write.call_args.args[0], game.control / "console.txt")
        game.rpc({"cmd": "old"})
        game.rpc({"cmd": "future"})
        used = controls.evidence(self.ctx, self.start)
        self.assertEqual(used["observation"], 0)
        self.assertEqual(used["staging"], [dict(game="client", cmd="console.txt", route="file", count=1, result="written")])
        self.assertCountEqual([row["cmd"] for row in used["unclassified"]], ["console", "old", "future"])
        self.assertNotIn("private", self.log.getvalue() + json.dumps(used))

    def test_failure_evidence_precedes_cleanup_and_flow_history_includes_it(self):
        ctx = self.ctx
        ctx.host._rpc.side_effect = [dict(ok=True, harness=dict(route="fixture", staging=True)),
                                     dict(ok=True, harness=dict(route="console", staging=True))]

        def fail(session):
            session.host.rpc({"cmd": "place"})
            raise session.failure("lost copy")

        ctx.registry = {"visit": Mock(fixture="actors", run=fail)}
        for game in ctx.games:
            game.read_status = Mock(return_value={"player_id": 1})
        for name in ("lock_order_reports", "check_dialogue_trace", "replay_refusals_mark", "replay_refusals_line",
                     "check_world", "fold_local_history", "git_head"):
            setattr(ctx, name, Mock(return_value=""))

        def cleanup():
            ctx.host.rpc({"cmd": "console"})
            return []

        ctx.settle_baseline = cleanup
        with tempfile.TemporaryDirectory() as temp, patch.object(runner, "TEST_HOME", Path(temp)):
            ctx.history_path = Mock(return_value=Path(temp) / "history.jsonl")
            result = ctx.run_flow("visit", set(), watch_graphs=False)
            ctx.record_flow_history(result)
            failure = json.loads(next(Path(temp).rglob("at-failure.json")).read_text())
            history = json.loads(ctx.history_path().read_text())
        self.assertFalse(history["passed"])
        self.assertEqual([row["cmd"] for row in failure["controls"]["staging"]], ["place"])
        self.assertCountEqual([row["cmd"] for row in history["controls"]["staging"]], ["place", "console"])

    def test_export_marks_setup_inside_a_composite_without_carrying_it_into_the_next_call(self):
        ctx = self.ctx
        ctx.booted_save = Mock(return_value=None)
        ctx.REPRO_SCENE = [{"npcs": []}]
        with tempfile.TemporaryDirectory() as temp, patch.object(repro, "RECORDINGS", Path(temp)):
            path = Path(ctx.record_start("press"))
            ctx.host._rpc.return_value = dict(ok=True, harness=dict(route="fixture", staging=True))
            ctx.host.rpc({"cmd": "aim_swing"})
            ctx.guest._rpc.return_value = dict(ok=True, harness=dict(route="input", staging=False))
            ctx.guest.rpc({"cmd": "mouse"})
            ctx.record_call("act", {"game": "guest", "spec": {}}, True)
            ctx.guest.rpc({"cmd": "key"})
            ctx.record_call("press", {"game": "guest", "key": "e"}, True)
            entries = [json.loads(line) for line in path.read_text().splitlines()]
        self.assertTrue(entries[0]["setup"])
        self.assertEqual(entries[1]["controls"]["input"], 1)
        self.assertEqual(entries[2]["controls"], dict(input=1, observation=0, staging=[], unclassified=[]))
        text = repro.export_scenario(entries, "press", "setup and input", [])
        self.assertIn("staging=1 (aim_swing)\n        ctx.act(", text)
        self.assertEqual(text.count("Recorded controls"), 1)
        self.assertIn("ctx.hold_key(", text)
