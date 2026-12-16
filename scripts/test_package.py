"""Exercise the player archive without a compiler, Skyrim or a live installation."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from zipfile import ZipFile


class PlayerPackage(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        # A pre-push hook exports the caller's Git directory even after we change directories.
        self.env = {key: value for key, value in os.environ.items() if not key.startswith("GIT_")}
        self.env["COOP_SKYRIM_VERSION"] = "1.7.104"
        subprocess.run(["git", "init", "-q"], cwd=self.root, env=self.env, check=True)
        self.assertTrue((self.root / ".git").is_dir())
        scripts = self.root / "scripts"
        scripts.mkdir()
        for name in ("package.sh", "skyrim_runtime.py"):
            shutil.copy(Path(__file__).with_name(name), scripts)
        for path in ("docs/install.md", "docs/playtest.md", "LICENSE", "NOTICE", "xmake.lua",
                     "assets/SkyrimCoopStart.esp", "Code/plugin/Ui/assets/join.rml", "Code/plugin/Ui/assets/fixtures/hud.json"):
            file = self.root / path
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(path)
        tools = self.root / "build/toolchains/msvc-bin"
        tools.mkdir(parents=True)
        commands = {"xmake": 'echo "$@" >> build/commands',
                    "git": 'if [ "$1" = describe ]; then echo archive/audio-watch-9-gabcdef123; else echo abcdef123; fi'}
        for name, body in commands.items():
            path = tools / name
            path.write_text(f"#!/bin/sh\n{body}\n")
            path.chmod(0o755)
        built = self.root / "build/package-build/1.7.104/windows/x64/dev"
        built.mkdir(parents=True)
        self.dll = built / "SkyrimCoop.dll"
        self.dll.write_bytes(b"archive/audio-watch-9-gabcdef123\0")
        (built / "SkyrimCoop.pdb").write_bytes(b"symbols")

    def package(self):
        return subprocess.run(["bash", "scripts/package.sh"], cwd=self.root, env=self.env, text=True, capture_output=True)

    def test_tag_with_a_slash_still_makes_one_discoverable_archive_and_adjacent_symbols(self):
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        output = self.root / "build/package"
        archives = list(output.glob("SkyrimCoop-*.zip"))
        self.assertEqual(len(archives), 1, result.stdout)
        archive = archives[0]
        self.assertEqual(archive.name, "SkyrimCoop-archive-audio-watch-9-gabcdef123-skyrim-1.7.104.zip")
        with ZipFile(archive) as package:
            self.assertEqual(package.read("SKSE/Plugins/SkyrimCoop.dll"), self.dll.read_bytes())
            self.assertIn("SKSE/Plugins/SkyrimCoop/ui/join.rml", package.namelist())
            self.assertFalse(any("fixtures/" in name or name.endswith(".pdb") for name in package.namelist()))
        symbols = output / (archive.stem + "-symbols")
        self.assertEqual((symbols / "BUILD").read_text().strip(), "abcdef123")
        self.assertEqual((symbols / "SkyrimCoop.pdb").read_bytes(), b"symbols")
        configure = (self.root / "build/commands").read_text().splitlines()[0].split()
        self.assertIn("--test_harness=n", configure)
        self.assertIn("--profiler=n", configure)

    def test_ignored_source_in_a_player_folder_cannot_enter_the_archive(self):
        (self.root / ".gitignore").write_text("scratch.cpp\n")
        scratch = self.root / "Code/sync/trade/rules/scratch.cpp"
        scratch.parent.mkdir(parents=True)
        scratch.touch()
        result = self.package()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Code/sync/trade/rules/scratch.cpp", result.stderr)
        self.assertFalse((self.root / "build/commands").exists())
        subprocess.run(["git", "add", "-f", str(scratch)], cwd=self.root, env=self.env, check=True)
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_player_package_refuses_leftover_development_binaries(self):
        for marker in (b"SkyrimCoopHotReload", b"Tracy Profiler"):
            with self.subTest(marker=marker):
                self.dll.write_bytes(marker)
                self.assertNotEqual(self.package().returncode, 0)
                self.assertFalse(list((self.root / "build/package").rglob("*.zip")))
