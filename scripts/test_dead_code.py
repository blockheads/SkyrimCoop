"""The dead-code check follows the current plugin build, including archive members dropped at link."""
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dead_code  # noqa: E402


class PluginObjects(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name).resolve()
        self.objects = self.root / "build/.objs"
        self.map = self.write("build/windows/x64/dev/SkyrimCoop.map", 300)
        self.entries = []
        for target in dead_code.TARGETS:
            self.add(target, f"Code/{target}.cpp")

    def write(self, name, timestamp):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
        os.utime(path, (timestamp, timestamp))
        return path

    def add(self, target, source, mode="dev"):
        self.write(source, 100)
        obj = self.write(f"build/.objs/{target}/windows/x64/{mode}/{source}.obj", 200)
        self.entries.append({"file": source, "directory": str(self.root),
                             "arguments": ["clang-cl", "-Fo" + obj.relative_to(self.root).as_posix()]})
        return obj

    def selected(self):
        return dead_code.plugin_objects(self.entries, self.objects, self.map, self.root)

    def test_only_current_outputs_even_when_an_old_target_has_a_newer_object(self):
        source = "Code/sync/dialogue/rules/Menu.cpp"
        active = self.add("SkyrimCoopRules", source)
        transfer = self.add("SkyrimSaveTransfer", "Code/sync/join/SaveTransfer.cpp")
        # One source moved targets. Another was deleted, leaving its old object behind.
        self.write(f"build/.objs/SkyrimCoopSync/windows/x64/dev/{source}.obj", 250)
        self.write("build/.objs/SkyrimCoopObjects/windows/x64/dev/Code/plugin/Deleted.cpp.obj", 250)
        for target in ("SkyrimCoopLoader", "SkyrimCoopVanillaHarness", "GameTests"):
            self.add(target, source)
        for mode in ("release", "debug"):
            self.add("SkyrimCoopSync", source, mode)
        self.add("SkyrimCoopObjects", "Code/external/Vendor.cpp")
        self.add("SkyrimCoopObjects", "Code/tests/Test.cpp")
        selected = self.selected()
        self.assertEqual(selected[active], Path(source))
        self.assertIn(transfer, selected)
        self.assertEqual(len(selected), len(dead_code.TARGETS) + 2)

    def test_a_source_left_out_of_the_plugin_cannot_hide_behind_an_old_object_or_a_test_build(self):
        source = "Code/hooks/Intercepts/Old.cpp"
        self.add("GameTests", source)
        self.write(f"build/.objs/SkyrimCoopObjects/windows/x64/dev/{source}.obj", 250)
        with self.assertRaisesRegex(ValueError, source):
            self.selected()

    def test_the_harness_is_required_only_when_enabled(self):
        source = "Code/harness/TestHarness/Fixture.cpp"
        self.write(source, 100)
        self.add("SkyrimCoopObjects", "Code/plugin/Main.cpp")
        base = self.entries[-1]["arguments"]
        self.entries[-1]["arguments"] = [*base, "-DCOOP_TEST_HARNESS=0"]
        self.selected()
        for flag in ("-D", "/D"):
            for args in ([flag + "COOP_TEST_HARNESS=1"], [flag, "COOP_TEST_HARNESS=1"]):
                with self.subTest(args=args):
                    self.entries[-1]["arguments"] = base + args
                    with self.assertRaisesRegex(ValueError, source):
                        self.selected()
        self.add("SkyrimCoopObjects", source)
        self.selected()

    def test_a_rule_must_compile_in_the_isolated_rules_library(self):
        self.add("SkyrimCoopSync", "Code/sync/mounts/rules/Board.cpp")
        with self.assertRaisesRegex(ValueError, "SkyrimCoopRules"):
            self.selected()

    def test_windows_and_quoted_outputs(self):
        obj = self.add("SkyrimCoopPlugin", "Code/plugin/Player Entry.cpp")
        name = str(obj.relative_to(self.root)).replace("/", "\\")
        entry = self.entries[-1]
        del entry["arguments"]
        entry["command"] = f'clang-cl /Fo"{name}" "Code/plugin/Player Entry.cpp"'
        self.assertIn(obj, self.selected())
        entry["output"] = name
        del entry["command"]
        self.assertIn(obj, self.selected())

    def test_missing_target_and_stale_link_are_errors(self):
        first = self.entries.pop()
        with self.assertRaisesRegex(ValueError, "no Windows dev objects"):
            self.selected()
        self.entries.append(first)
        obj = self.add("Network", "Code/network/Link.cpp")
        os.utime(obj, (400, 400))
        with self.assertRaisesRegex(ValueError, "stale"):
            self.selected()
        os.utime(obj, (50, 50))
        with self.assertRaisesRegex(ValueError, "stale"):
            self.selected()
        obj.unlink()
        with self.assertRaises(FileNotFoundError):
            self.selected()


class Symbols(unittest.TestCase):
    def test_an_unreadable_object_is_not_an_empty_object(self):
        with mock.patch.object(dead_code.subprocess, "run", return_value=mock.Mock(stdout="")) as run:
            dead_code.functions_of(Path("Bad.cpp.obj"))
        self.assertTrue(run.call_args.kwargs["check"])

    def test_only_out_of_line_functions_absent_from_the_map_are_dead(self):
        symbols = """Number: 1
Selection: NoDuplicates (0x1)
Number: 2
Selection: Any (0x2)
"""
        for name, section, storage in (("?Dead", 1, "External"), ("?Live", 1, "External"), ("?Inline", 2, "External"),
                                       ("?Weak", 1, "WeakExternal"), ("??2@YA", 1, "External")):
            symbols += f"""Name: {name}
Section: .text ({section})
ComplexType: Function (0x2)
StorageClass: {storage} (0x2)
}}
"""
        with tempfile.TemporaryDirectory() as root:
            link = Path(root) / "SkyrimCoop.map"
            link.write_text(" 0001:00000000 00000321H .text CODE\n"
                            " 0001:00000010 ?Live 0000000180001010 f MyFile.cpp.obj\n")
            kept = dead_code.kept(link)
        self.assertEqual(kept, {"?Live"})
        self.assertEqual(set(dead_code.comdat_functions(symbols)) - kept, {"?Dead"})


if __name__ == "__main__":
    unittest.main()
