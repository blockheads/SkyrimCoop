"""A duo on a mod pack, without Skyrim."""
import argparse
import hashlib
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, Mock, patch

from coop_harness import Session
from coop_harness.common import WINDOWS
from coop_harness.errors import Inconclusive, TestFailure
from coop_harness.game import Game
from coop_harness.offline import polls
from coop_harness.test_join_world import KEPT, heartbeat
from coop_harness import test_graphs


class PackDuoTests(unittest.TestCase):
    """Generic prepared-pack metadata (pack.json), INI merging, DLL overrides, and cgroup caps."""

    VALID_SHA = "a" * 64

    def test_load_pack_dir_reads_pack_json_and_resolves_by_name_or_path(self):
        from coop_harness import common
        with tempfile.TemporaryDirectory() as temp:
            packs = Path(temp) / "packs"
            pack_dir = packs / "sample"
            pack_dir.mkdir(parents=True)
            (pack_dir / "pack.json").write_text(json.dumps({
                "name": "Sample Pack",
                "managed": True,
                "source": "../steam",
                "documents": "docs",
                "local": "../local",
                "plugins_sha256": self.VALID_SHA.upper(),
                "skyrim_ini": {"General": {"uiReferencesArrayDefaultSize": "16"}},
                "skyrim_custom_ini": {"Archive": {"sResourceArchiveList": "Slim00.bsa"}},
                "winedlloverrides": ["d3dcompiler_47=n,b"],
                "memory_high": {"boot": "6G", "world": "2560M"},
            }))
            loaded = common._load_pack_dir(pack_dir)
            self.assertEqual(loaded["name"], "Sample Pack")
            self.assertRegex(loaded["slug"], r"^Sample-Pack-[0-9a-f]{8}$")
            self.assertTrue(loaded["managed"])
            self.assertEqual(loaded["plugins_sha256"], self.VALID_SHA)
            self.assertEqual(loaded["source"], (Path(temp) / "packs/steam").resolve())
            self.assertEqual(loaded["documents"], (pack_dir / "docs").resolve())
            self.assertEqual(loaded["local"], (Path(temp) / "packs/local").resolve())
            self.assertEqual(loaded["skyrim_custom_ini"], {"Archive": {"sResourceArchiveList": "Slim00.bsa"}})
            self.assertEqual(loaded["pin_env"], {"COOP_PACK": str(pack_dir.resolve())})

            pack_a = packs / "dir-a"
            pack_b = packs / "dir-b"
            pack_a.mkdir()
            pack_b.mkdir()
            (pack_a / "pack.json").write_text(json.dumps({"name": "Pack A"}))
            (pack_b / "pack.json").write_text(json.dumps({"name": "Pack-A"}))
            self.assertNotEqual(common._load_pack_dir(pack_a)["slug"], common._load_pack_dir(pack_b)["slug"])

            with patch.dict("os.environ", {"COOP_PACK": "1", "COOP_PACK_DIR": str(pack_dir)}):
                self.assertEqual(common._enabled_pack()["slug"], loaded["slug"])
            with patch.dict("os.environ", {"COOP_PACK": "sample", "COOP_PACK_DIR": str(packs / "other")}):
                self.assertEqual(common._enabled_pack()["game"], pack_dir.resolve())
            rel_cwd = pack_dir.parent
            old_cwd = Path.cwd()
            try:
                os.chdir(rel_cwd)
                with patch.dict("os.environ", {"COOP_PACK": "./sample"}):
                    resolved = common._enabled_pack()
                    self.assertEqual(resolved["game"], pack_dir.resolve())
                    self.assertEqual(resolved["slug"], loaded["slug"])
            finally:
                os.chdir(old_cwd)

    def test_pack_manifest_validation_sms_fallback_and_shallow_root(self):
        from coop_harness import common
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            bad = root / "bad"
            bad.mkdir()
            for payload in (
                ["not", "an", "object"],
                {"managed": "false"},
                {"winedlloverrides": "version=n,b"},
                {"plugins_sha256": "deadbeef"},
                {"skyrim_ini": ["bad"]},
                {"memory_high": {"boot": "-1G"}},
                {"memory_high": {"other": "1G"}},
            ):
                (bad / "pack.json").write_text(json.dumps(payload))
                with self.assertRaises(ValueError):
                    common._load_pack_dir(bad)

            empty_dir = root / "empty"
            empty_dir.mkdir()
            with self.assertRaises(ValueError):
                common.resolve_pack(str(empty_dir))

            fake_sms = json.dumps({
                "enabled": "GTS",
                "settings": {"game": str(empty_dir), "documents": str(root / "docs"), "local": str(root / "loc")},
            })
            with patch.dict("os.environ", {"COOP_PACK_DIR": str(empty_dir)}), \
                 patch.object(common.subprocess, "run", return_value=argparse.Namespace(stdout=fake_sms)):
                sms_pack = common.resolve_pack("1")
            self.assertEqual(sms_pack["name"], "GTS")
            self.assertEqual(sms_pack["pin_env"], {"COOP_PACK": "1", "COOP_PACK_DIR": ""})

        shallow = common._pack_hardlink_root(Path("/tmp/shallow"))
        self.assertEqual(shallow, Path("/tmp/skyrim-coop-duo/game-pack"))
        root_child = common._pack_hardlink_root(Path("/shallow"))
        self.assertEqual(root_child, common.TEST_HOME / "game-pack")

    @unittest.skipIf(WINDOWS, "Linux pack preparation and cgroup limits")
    def test_managed_pack_skips_link_tree_and_refreshes_prefix_and_acls(self):
        from coop_harness import runtime
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            pack_dir = root / "packs/sample"
            (pack_dir / "Data/SKSE/Plugins").mkdir(parents=True)
            (pack_dir / "d3dcompiler_47.dll").write_bytes(b"dll")
            (pack_dir / "Skyrim_Default.ini").write_text("[General]\n")
            (pack_dir / "Low.ini").write_text("[Display]\n")
            docs, local = root / "docs", root / "local"
            docs.mkdir()
            local.mkdir()
            (docs / "Skyrim.ini").write_text("[General]\nsLanguage=ENGLISH\n[Extra]\nOldKey=1\n")
            (docs / "SkyrimPrefs.ini").write_text("[Display]\n")
            plugins_bytes = b"*Mod.esp\n"
            (local / "Plugins.txt").write_bytes(plugins_bytes)
            sha = hashlib.sha256(plugins_bytes).hexdigest()
            pack_meta = {
                "name": "sample",
                "slug": "sample-12345678",
                "game": pack_dir,
                "source": root / "steam",
                "documents": docs,
                "local": local,
                "managed": True,
                "plugins_sha256": sha,
                "skyrim_ini": {"General": {"uiReferencesArrayDefaultSize": "16"}, "Extra": {"OverrideKey": "A"}},
                "skyrim_custom_ini": {"Archive": {"sResourceArchiveList": "Slim00.bsa"}},
                "winedlloverrides": ["version=n,b"],
                "memory_high": {"boot": "6G", "world": "2560M"},
            }
            session = Session()
            self.addCleanup(session.close)
            xaudio = patch.object(session, "install_native_xaudio")  # its own tests cover it
            xaudio.start()
            self.addCleanup(xaudio.stop)
            game = Game("", install=pack_dir, prefix=root / "pack-prefix-sample-host")
            (game.prefix / "pfx/drive_c/users/steamuser").mkdir(parents=True)
            session.games = (game, Game("client", install=pack_dir, prefix=root / "pack-prefix-sample-client"))
            session.host, session.guest = session.games
            sudo_ok = lambda *cmd: argparse.Namespace(returncode=0, stdout="", stderr="")
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "link_pack_tree") as link_mock, \
                 patch.object(session, "instance_users", return_value=["coop2"]), \
                 patch.object(session, "instance_user", return_value="coop2"), \
                 patch.object(session, "shown", return_value=True), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "enable_bundled_start"), \
                 patch.object(session, "sudo", side_effect=sudo_ok) as sudo_mock:
                session.ensure_duo_game()
                link_mock.assert_not_called()
                session.prepare_prefix(_game=game)
                env = session.game_env(_game=game)
                acl_targets = [call.args[-1] for call in sudo_mock.call_args_list if call.args and call.args[0] == "setfacl"]
                self.assertIn(str(game.my_games), acl_targets)
                self.assertIn(str(game.my_games.parent / "Skyrim.INI"), acl_targets)
            self.assertIn("OverrideKey=A", (game.my_games / "Skyrim.ini").read_text())
            self.assertIn("sResourceArchiveList=Slim00.bsa", (game.my_games / "SkyrimCustom.ini").read_text())

            # Source INI edit + removed override key + removed skyrim_custom_ini refreshes cleanly on reused prefix.
            (docs / "Skyrim.ini").write_text("[General]\nsLanguage=FRENCH\n")
            pack_meta["skyrim_ini"] = {"General": {"uiReferencesArrayDefaultSize": "16"}}
            pack_meta["skyrim_custom_ini"] = {}
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "instance_user", return_value=None), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "enable_bundled_start"):
                session.prepare_prefix(_game=game)
            ini_text = (game.my_games / "Skyrim.ini").read_text()
            self.assertIn("sLanguage=FRENCH", ini_text)
            self.assertNotIn("OverrideKey=A", ini_text)
            self.assertFalse((game.my_games / "SkyrimCustom.ini").exists())

            # Failed setfacl fails clearly, and non-pack skips Skyrim.INI creation.
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "instance_user", return_value="coop2"), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "sudo", return_value=argparse.Namespace(returncode=1, stdout="", stderr="denied")):
                with self.assertRaises(TestFailure):
                    session.prepare_prefix(_game=game)

            non_pack_game = Game("", install=pack_dir, prefix=root / "non-pack-host")
            (non_pack_game.prefix / "pfx/drive_c/users/steamuser").mkdir(parents=True)
            session.games = (non_pack_game, session.guest)
            session.host = non_pack_game
            with patch.multiple(runtime, PACK=None, GAME=pack_dir, STEAM_GAME=root / "steam"), \
                 patch.object(session, "instance_user", return_value="coop2"), \
                 patch.object(session, "own_prefix"), \
                 patch.object(session, "enable_bundled_start"), \
                 patch.object(session, "sudo", side_effect=sudo_ok):
                session.prepare_prefix(_game=non_pack_game)
            self.assertFalse((non_pack_game.my_games.parent / "Skyrim.INI").exists())

            # plugins_sha256 rejects modified or missing Plugins.txt.
            (local / "Plugins.txt").write_text("*Changed.esp\n")
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"):
                with self.assertRaises(TestFailure):
                    session.ensure_duo_game()
            (local / "Plugins.txt").unlink()
            with patch.multiple(runtime, PACK=pack_meta, GAME=pack_dir, STEAM_GAME=root / "steam"):
                with self.assertRaises(TestFailure):
                    session.ensure_duo_game()

            overrides = env["WINEDLLOVERRIDES"].split(";")
            self.assertIn("version=n,b", overrides)
            self.assertIn("d3dcompiler_47=n,b", overrides)

    @unittest.skipIf(WINDOWS, "Linux pack preparation and cgroup limits")
    def test_pack_cgroup_lifecycle_and_transitions(self):
        from coop_harness import runtime
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            cg_root = root / "cgroup"
            cg_root.mkdir()
            (cg_root / "cgroup.subtree_control").write_text("memory\n")
            session = Session()
            self.addCleanup(session.close)
            game = Game("", install=root / "pack", prefix=root / "prefix-host")
            guest = Game("client", install=root / "pack", prefix=root / "prefix-client")
            session.games = (game, guest)
            session.host, session.guest = game, guest
            pack_meta = {"name": "sample", "slug": "sample-12345678", "memory_high": {"boot": "6G", "world": "2560M"}}

            removed = []
            with patch.multiple(runtime, PACK=pack_meta, CGROUP_ROOT=cg_root), \
                 patch.object(session, "sudo", return_value=argparse.Namespace(returncode=0, stdout="", stderr="")), \
                 patch.object(session, "_sudo_write", return_value=argparse.Namespace(returncode=1, stderr="perm")), \
                 patch.object(session, "_remove_pack_cgroup", side_effect=lambda _game=None: removed.append(_game)):
                self.assertIsNone(session._ensure_pack_cgroup("6G", _game=game))
                self.assertEqual(removed, [game])

            writes = []
            with patch.multiple(runtime, PACK=pack_meta, CGROUP_ROOT=cg_root), \
                 patch.object(session, "sudo", side_effect=lambda *cmd: (cg_root / "sample-12345678-host").mkdir(exist_ok=True) or argparse.Namespace(returncode=0, stdout="", stderr="")), \
                 patch.object(session, "_sudo_write", side_effect=lambda path, text: writes.append((path.name, text.strip())) or argparse.Namespace(returncode=0, stderr="")), \
                 patch.object(session, "wait_for", side_effect=[{"pid": 1}, True]), \
                 patch.object(session, "run_console"):
                cg_path = session._ensure_pack_cgroup("6G", _game=game)
                self.assertIsNotNone(cg_path)
                session.await_launch(argparse.Namespace(cell="QASmoke", save="", boot_timeout=1, world_timeout=1), Mock(), _game=game)
            self.assertEqual(writes[0], ("memory.high", str(6 * (1 << 30))))
            self.assertEqual(writes[1], ("memory.high", str(2560 * (1 << 20))))

            # finishes_join lowers guest memory.high only after the admitted player is ready.
            def ready(what, predicate, timeout, *, explain=None):
                cap.assert_not_called()
                result = predicate()
                self.assertTrue(result, what)
                return result

            with patch.object(session, "apply_pack_world_memcap") as cap, \
                 patch.object(session, "wait_for", side_effect=ready), \
                 patch.object(game, "read_status", return_value=dict(heartbeat("hosting", transfer=False), player_id=1)), \
                 patch.object(guest, "read_status", return_value=heartbeat()), \
                 patch.object(session, "player_record", return_value={"key": KEPT["key"]}) as record, \
                 patch.object(session, "both_see_each_other", return_value={"host": {21: [1, 2, 3]}, "client": {22: [4, 5, 6]}}), \
                 patch.object(session, "menus", return_value={"HUD Menu"}), \
                 patch.object(session, "world_sync_problems", return_value=[]):
                session.finishes_join("saved world")
                record.assert_called_once_with("client")
                cap.assert_called_once_with(_game=guest)

            # start_game wrapper warns on failed cgroup.procs write and still execs Skyrim launcher.
            shim_dir = root / "bin"
            shim_dir.mkdir()
            sudo_shim = shim_dir / "sudo"
            sudo_shim.write_text("#!/usr/bin/env bash\nexit 1\n")
            sudo_shim.chmod(0o755)
            fake_cmd = [str(root / "run-ok")]
            (root / "run-ok").write_text("#!/usr/bin/env bash\necho started-ok\n")
            (root / "run-ok").chmod(0o755)
            (root / "runs").mkdir()
            captured = {}

            def fake_popen(cmd, **kwargs):
                captured["cmd"] = cmd
                if stdout := kwargs.get("stdout"):
                    stdout.close()
                return Mock()

            with patch.multiple(runtime, PACK=pack_meta, CGROUP_ROOT=cg_root, PROTON=root, ROOT=root), \
                 patch.object(session, "ensure_user_steam"), \
                 patch.object(session, "instance_user", return_value=None), \
                 patch.object(session, "as_instance_user", return_value=fake_cmd), \
                 patch.object(session, "game_env", return_value=dict(os.environ)), \
                 patch.object(session, "_ensure_pack_cgroup", return_value=cg_root / "sample-12345678-host"), \
                 patch.object(runtime.subprocess, "Popen", side_effect=fake_popen):
                session.start_game(root / "runs", _game=game)
            res = subprocess.run(captured["cmd"], env={**os.environ, "PATH": f"{shim_dir}:{os.environ['PATH']}"}, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0)
            self.assertIn("started-ok", res.stdout)
            self.assertIn("warning: could not attach", res.stderr)
            self.assertIn("warning: the game runs at normal priority", res.stderr)

            # stop_game cleans up cgroup.
            with patch.multiple(runtime, PACK=pack_meta), \
                 patch.object(session, "prefix_processes", return_value=[]), \
                 patch.object(session, "_remove_pack_cgroup") as rm_cg:
                self.assertTrue(session.stop_game(_game=game))
                rm_cg.assert_called_once_with(_game=game)

    def test_duo_lock_pins_pack_and_mcp_switch_failures_keep_env(self):
        from coop_harness import mcp_tools
        from coop_harness.actions import repro

        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = None
        pin = {"COOP_PACK": "/tmp/canonical-pack"}
        with patch.object(repro, "PACK", {"pin_env": pin}):
            lock = session.duo_lock("worker")
        if lock is not None:
            self.assertIn("COOP_PACK=/tmp/canonical-pack", lock.stop_command)

        # Invalid pack returns tool failure and preserves os.environ.
        with tempfile.TemporaryDirectory() as temp:
            pack_dir = Path(temp) / "gts"
            pack_dir.mkdir()
            (pack_dir / "pack.json").write_text(json.dumps({"name": "gts"}))
            fake_session = MagicMock(REPRO_RECORDING=None)
            fake_session.games = [argparse.Namespace(name="", read_status=lambda: None), argparse.Namespace(name="client", read_status=lambda: None)]
            fake_session.duo_lock.return_value = None
            with patch.dict("os.environ", {"COOP_PACK": "0", "COOP_PACK_DIR": ""}), \
                 patch.object(mcp_tools, "PACK", None), \
                 patch.object(mcp_tools, "session", fake_session), \
                 patch.object(mcp_tools, "duo", {"process": None, "log": None, "pending_world_cap": False}):
                bad_res = mcp_tools.TOOLS["duo_start"](pack="missing-pack-xyz")
                self.assertFalse(bad_res["ok"])
                self.assertIn("not found", bad_res["failure"])
                self.assertEqual(os.environ.get("COOP_PACK"), "0")

                # pack="0" matches non-pack directly without reloading.
                booting = Mock()
                booting.poll.return_value = None
                with patch.object(mcp_tools, "duo", {"process": booting, "log": None, "pending_world_cap": False}):
                    ok_res = mcp_tools.TOOLS["duo_start"](pack="0")
                self.assertTrue(ok_res["ok"])

                # Failed reload_harness restores original COOP_PACK / COOP_PACK_DIR.
                fake_server = argparse.Namespace(reload_harness=Mock(side_effect=RuntimeError("boom")))
                target = mcp_tools._resolve_pack_target(str(pack_dir))
                with patch.dict("sys.modules", {"__main__": fake_server}), \
                     patch.object(mcp_tools, "shared", {"session": fake_session, "_orig_pack_dir": ""}):
                    with self.assertRaises(TestFailure):
                        mcp_tools._switch_pack(target)
                self.assertEqual(os.environ.get("COOP_PACK"), "0")
                self.assertEqual(os.environ.get("COOP_PACK_DIR"), "")

                # _maybe_apply_world_memcap applies world cap once when world_ready becomes True.
                fake_session.host.read_status.return_value = {"session": {"world_ready": True}}
                duo_state = {"process": None, "log": None, "pending_world_cap": True}
                with patch.object(mcp_tools, "duo", duo_state):
                    mcp_tools._maybe_apply_world_memcap()
                    self.assertFalse(duo_state["pending_world_cap"])
                    fake_session.apply_pack_world_memcap.assert_called_once_with(_game=fake_session.host)

    def test_parse_cgroup_size(self):
        from coop_harness.runtime import parse_cgroup_size
        self.assertEqual(parse_cgroup_size("6G"), 6 * (1 << 30))
        self.assertEqual(parse_cgroup_size("2560M"), 2560 * (1 << 20))
        self.assertEqual(parse_cgroup_size("1024K"), 1024 * (1 << 10))
        self.assertEqual(parse_cgroup_size(4096), 4096)
        self.assertEqual(parse_cgroup_size("max"), "max")
        for bad in ("", "-1M", "10X", True, "nan", "0"):
            with self.assertRaises(ValueError):
                parse_cgroup_size(bad)

    def test_world_change_closes_open_door_and_waits_for_events(self):
        session = Session()
        self.addCleanup(session.close)
        ref = 0x200CAAC
        host_ref = {"base": 0x2C155, "type": "DOOR", "position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0],
                    "scale": 1.0, "open_state": 1, "lock": {"locked": False, "level": 25}}
        guest_ref = dict(host_ref, lock=dict(host_ref["lock"]))
        event_calls = {"client": 0}
        console_log = []

        session.pick_reference = lambda refs, *pick: ref
        session.engine_events = lambda game, since=0: ([], 10 if since == 0 else since)
        def world_state(game, refs=None):
            return {ref: dict(host_ref if game == "" else guest_ref)}
        def object_command(game, req):
            console_log.append((game, req))
            if req.get("cmd") == "door_open":
                (host_ref if game == "" else guest_ref)["open_state"] = 1 if req.get("open") else 3
        def console_on(game, line):
            console_log.append((game, line))
            if ".lock " in line:
                host_ref["lock"] = {"locked": True, "level": 25}
                guest_ref["lock"] = {"locked": True, "level": 25}
            elif line.endswith(".unlock"):
                host_ref["lock"] = {"locked": False, "level": 25}
                guest_ref["lock"] = {"locked": False, "level": 25}
        def object_events(game, since, obj):
            if game == "":
                return ["lock_changed", "open"]
            event_calls["client"] += 1
            return ["lock_changed"] if event_calls["client"] == 1 else ["lock_changed", "open"]
        session.world_state = world_state
        session.object_command = object_command
        session.console_on = console_on
        session.at_rest = lambda game, obj, timeout=5: console_log.append(("at_rest", game, obj))
        session.object_events = object_events
        session.wait_for = polls(10)

        diffs = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertEqual(diffs, {})
        self.assertEqual(console_log[:4], [("at_rest", "", ref),
                                           ("at_rest", "client", ref),
                                           ("", {"cmd": "door_open", "object": ref, "open": False}),
                                           ("client", {"cmd": "door_open", "object": ref, "open": False})])
        self.assertEqual(console_log[-2:], [("", {"cmd": "door_open", "object": ref, "open": True, "snap": False}),
                                            ("client", {"cmd": "door_open", "object": ref, "open": True, "snap": False})])
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))
        self.assertGreaterEqual(event_calls["client"], 2)

        # If either door never stops swinging before staging, fail that change with "stage" without issuing door_open.
        console_log.clear()
        orig_at_rest = session.at_rest
        session.at_rest = Mock(side_effect=TestFailure("[client] door swinging"))
        swinging = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("stage", swinging)
        self.assertEqual(console_log, [])
        session.at_rest = orig_at_rest

        # If staging fails on the guest, the failure still surfaces AND both games reopen in cleanup.
        console_log.clear()
        orig_object_command = object_command
        def failing_close(game, req):
            console_log.append((game, req))
            if req.get("cmd") == "door_open" and req.get("open") is False and game == "":
                host_ref["open_state"] = 3
            elif req.get("cmd") == "door_open" and req.get("open") is True:
                (host_ref if game == "" else guest_ref)["open_state"] = 1
        session.object_command = failing_close
        stage_failed = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("stage", stage_failed)
        self.assertEqual(console_log[-2:], [("", {"cmd": "door_open", "object": ref, "open": True, "snap": False}),
                                            ("client", {"cmd": "door_open", "object": ref, "open": True, "snap": False})])
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))

        # A host close timeout also reports "stage" and still reopens both doors without aborting.
        session.object_command = lambda game, req: (
            console_log.append((game, req)) or
            ((host_ref if game == "" else guest_ref).__setitem__("open_state", 1) if req.get("open") is True else None)
        )
        host_timeout = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("stage", host_timeout)
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))

        # If neither game reopens in cleanup, cleanup still reports "restore open" even when both doors match closed.
        def stuck_closed(game, req):
            console_log.append((game, req))
            if req.get("cmd") == "door_open" and not req.get("open"):
                (host_ref if game == "" else guest_ref)["open_state"] = 3
        session.object_command = stuck_closed
        unrestored = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("restore open", unrestored)
        host_ref["open_state"] = guest_ref["open_state"] = 1
        session.object_command = orig_object_command

        # Still fails loudly if events never match.
        session.object_events = lambda game, since, obj: ["lock_changed"] if game == "" else []
        loud = session.world_change_reaches_guest("lock", ("DOOR", 0), [], "{r}.lock 25", ["{r}.unlock"], {ref: dict(host_ref)})
        self.assertIn("events", loud)
        self.assertEqual((host_ref["open_state"], guest_ref["open_state"]), (1, 1))

    def test_wait_cell_startup_animations_polls_buttons_to_ready(self):
        session = Session()
        self.addCleanup(session.close)
        closed_hex = test_graphs.ActiveStatesTests.saved((("DweButton01", "Closed"),), header=0)
        ready_hex = test_graphs.ActiveStatesTests.saved((("DweButton01", "Ready"),), header=0)
        world_polls = {"": 0, "client": 0}
        reads = {"": 0, "client": 0}
        def world_state(game):
            world_polls[game] += 1
            plates = session.QASMOKE_COVER_PLATES[1:] if game == "" and world_polls[""] == 1 else session.QASMOKE_COVER_PLATES
            refs = {
                ref: {"base": 0x1BA5A, "has_3d": not (game == "" and world_polls[""] == 2 and ref == 0x0402A1B8)}
                for ref in plates
            }
            refs[0x32AE8] = {"base": 0x12345, "has_3d": True}
            return refs
        session.world_state = world_state
        def rpc_for(name):
            def rpc(req):
                if req.get("cmd") != "graph_state":
                    return {}
                reads[name] += 1
                # First Ready-eligible poll returns Closed on host; subsequent polls return Ready on both games.
                if name == "" and reads[name] == 1:
                    return {"ok": True, "state": closed_hex}
                return {"ok": True, "state": ready_hex}
            return rpc
        session.host.rpc = rpc_for("")
        session.guest.rpc = rpc_for("client")
        session.wait_for = polls(5)

        session.wait_cell_startup_animations()
        self.assertEqual(world_polls[""], 4)  # missing plate + no_3d + Closed + Ready
        self.assertEqual(reads[""], 8)        # 1 Closed + 7 Ready
        self.assertEqual(reads["client"], 7)

    def test_command_duo_waits_for_qasmoke_plates_only_without_pack(self):
        class StopBeforeSession(Exception):
            pass

        def run_with_pack(pack):
            session = Session()
            self.addCleanup(session.close)
            session.check_prerequisites = Mock()
            session.start_launch = Mock()
            session.await_or_relaunch = Mock()
            session.wait_cell_startup_animations = Mock()
            session.start_session = Mock(side_effect=StopBeforeSession())
            session.collect_logs = Mock()
            args = argparse.Namespace(save=None, cell="QASmoke", keep_running=True, run_dir=Path("/tmp"))
            with patch("coop_harness.commands.PACK", pack), tempfile.TemporaryDirectory() as folder:
                session.host.control = session.host.install = Path(folder)
                with self.assertRaises(StopBeforeSession):
                    session.command_duo(args)
            return session.wait_cell_startup_animations.call_count

        self.assertEqual(run_with_pack(None), 1)
        self.assertEqual(run_with_pack({"name": "pack"}), 0)

    def test_spawn_host_npc_cleans_up_npc_if_setup_fails(self):
        session = Session()
        self.addCleanup(session.close)
        commands = []
        actors_seq = iter([
            {},
            {
                str(0x000A2C94): {"identity": {"base": 0x000A2C8E}},   # unrelated placed NPC (< CREATED_ID)
                str(0xFF000100): {"identity": {"base": 0x000A2C8E}},   # unrelated dynamic spawn (wrong static base)
                str(0xFF000200): {"identity": {"base": 0xFF000999}},   # unrelated temporary-base actor
            },
            {
                str(0x000A2C94): {"identity": {"base": 0x000A2C8E}},
                str(0xFF000100): {"identity": {"base": 0x000A2C8E}},
                str(0xFF000200): {"identity": {"base": 0xFF000999}},
                str(0xFF000500): {"identity": {"base": 0x00023ABE}},   # created spawn matching requested base
            },
        ])
        last_actors = {}
        def local_player(game):
            nonlocal last_actors
            last_actors = next(actors_seq, last_actors)
            return {"local_actors": last_actors}
        session.local_player = local_player
        session.player_command = lambda game, req: {
            0xFF000200: {"original": 0x00099999, "forms": []},
            0xFF000600: {"original": 0x0003DF17, "forms": []},
        }.get(req.get("actor"), {}) if req.get("cmd") == "npc_templates" else {}
        session.console_on = lambda game, cmd: commands.append((game, cmd))
        def wait_for(desc, pred, timeout=5):
            if "new NPC loaded" in desc:
                for _ in range(5):
                    if matched := pred():
                        return matched
            raise TestFailure(desc)
        session.wait_for = wait_for

        with self.assertRaises(Inconclusive):
            session.spawn_host_npc("00023ABE")

        self.assertEqual(commands, [
            ("", "player.placeatme 00023ABE 1"),
            ("", "FF000500.disable"),
            ("", "FF000500.markfordelete"),
        ])

        commands.clear()
        actors_seq = iter([
            {},
            {str(0xFF000200): {"identity": {"base": 0xFF000999}}, str(0xFF000600): {"identity": {"base": 0xFF000AAA}}},
        ])
        with self.assertRaises(Inconclusive):
            session.spawn_host_npc("0003DF17")

        self.assertEqual(commands, [
            ("", "player.placeatme 0003DF17 1"),
            ("", "FF000600.disable"),
            ("", "FF000600.markfordelete"),
        ])
