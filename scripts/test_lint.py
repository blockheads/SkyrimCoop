"""lint.py reads the tools' findings in our files only, and gives the tools a command they can run."""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lint  # noqa: E402


def ran(output, returncode=0):
    return mock.patch.object(lint.subprocess, "run",
                             return_value=mock.Mock(stdout=output, stderr="", returncode=returncode))


class Findings(unittest.TestCase):
    def test_a_tidy_warning_in_our_code_is_found(self):
        with ran(f"{lint.ROOT}/Code/sync/core/World.cpp:12:5: warning: x [misc-const-correctness]\n"):
            self.assertEqual(lint.tidy("native", "Code/sync/core/World.cpp"),
                             ["Code/sync/core/World.cpp:12: x [misc-const-correctness]"])

    def test_a_library_header_warning_is_not_ours(self):
        with ran("/home/u/.xmake/packages/s/spdlog/include/a.h:1:1: warning: y [bugprone-x]\n"):
            self.assertEqual(lint.tidy("native", "Code/sync/core/World.cpp"), [])

    def test_a_file_the_tools_cannot_read_fails(self):
        with ran("error: unable to read PCH file x.pch [clang-diagnostic-error]\n"):
            self.assertEqual(len(lint.tidy("native", "Code/a.cpp")), 1)

    def test_a_tool_that_dies_is_not_clean(self):
        with ran("", returncode=-9):
            self.assertEqual(len(lint.tidy("native", "Code/a.cpp")), 1)
        with ran("", returncode=1):
            self.assertEqual(len(lint.tidy("native", "Code/a.cpp")), 1)

    def test_only_library_warnings_are_clean_and_a_library_compile_error_is_not(self):
        library = "/home/u/.xmake/packages/s/spdlog/include/a.h:1:1: "
        with ran(library + "error: y [clang-analyzer-x,-warnings-as-errors]\n", returncode=1):
            self.assertEqual(lint.tidy("native", "Code/a.cpp"), [])
        with ran(library + "error: no member named 'x' [clang-diagnostic-error]\n", returncode=1):
            self.assertEqual(len(lint.tidy("native", "Code/a.cpp")), 1)

    def test_a_stale_precompiled_header_is_left_out(self):
        stale = mock.Mock(stdout="error: file 'a.h' has been modified since the precompiled header 'a.pch' was built "
                                 "[clang-diagnostic-error]\n", stderr="", returncode=1)
        with mock.patch.object(lint.subprocess, "run", side_effect=[stale, mock.Mock(stdout="", returncode=0)]) as tool:
            self.assertEqual(lint.tidy("plugin", "Code/a.cpp"), [])
        self.assertIn("--extra-arg=/Y-", tool.call_args[0][0])


@unittest.skipUnless((lint.LLVM / "clang-tidy").is_file(), "needs the project LLVM toolchain")
class AstRules(unittest.TestCase):
    """The rules of Code/.clang-tidy, which each layer's own configuration inherits."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def found(self, rule, files):
        for path in (lint.ROOT / "Code").rglob(".clang-tidy"):
            copy = self.root / path.relative_to(lint.ROOT)
            copy.parent.mkdir(parents=True, exist_ok=True)
            copy.write_text(path.read_text())
        for name, text in files.items():
            (self.root / name).parent.mkdir(parents=True, exist_ok=True)
            (self.root / name).write_text(text)
        sources = [self.root / name for name in files if name.endswith(".cpp")]
        result = subprocess.run([lint.LLVM / "clang-tidy", "--quiet", "--experimental-custom-checks", f"--checks=-*,custom-{rule}",
                                 *sources, "--", "-std=c++23"], capture_output=True, text=True)
        return sorted((Path(m["path"]).relative_to(self.root).as_posix(), int(m["line"]))
                      for line in result.stdout.splitlines() if (m := lint.WARNING.match(line)))

    def test_host_and_every_game_definitions_are_apart(self):
        files = {}
        for folder in ("loot", "game", "core", "loot/rules"):
            files[f"Code/sync/{folder}/Loot.h"] = \
                "class HostLoot { struct Stock { void Read(); }; void Take(); }; class Loot { void Show(); };"
            both = ('#include "Loot.h"\nvoid HostLoot::Take() {}\nvoid Loot::Show() {}\n'
                    'namespace { struct Helper { void Run() {} }; }\n')
            files[f"Code/sync/{folder}/HostPickup.cpp"] = both + "void HostLoot::Stock::Read() {}\n"
            files[f"Code/sync/{folder}/Pickup.cpp"] = both
        self.assertEqual(self.found("host-implementation", files),
                         [("Code/sync/loot/HostPickup.cpp", 3), ("Code/sync/loot/Pickup.cpp", 2)])

    def test_an_engine_object_kept_by_raw_pointer(self):
        text = ("struct NiRefObject {}; struct Node : NiRefObject {}; struct TESObjectREFR {};\n"
                "static Node* s_node;\nthread_local Node* t_node;\nstruct FadeService { Node* m_node; int m_x; };\n"
                "struct Plain { TESObjectREFR* p; };\n")
        self.assertEqual(self.found("held-engine-pointer", {"Code/adapters/A.cpp": text, "Code/tests/A.cpp": text}),
                         [("Code/adapters/A.cpp", 2), ("Code/adapters/A.cpp", 4)])

    def test_a_thread_local_put_back_by_hand(self):
        text = ("#include <utility>\nthread_local int t_depth; void F();\n"
                "int A() { const int before = std::exchange(t_depth, 1); return before; }\n"
                "void B() { t_depth = 1; F(); t_depth = 0; }\n"
                "void C() { t_depth = 1; }\n"
                "struct Back { ~Back() { t_depth = 0; } };\n")
        self.assertEqual(self.found("hand-scoped", {"Code/hooks/A.cpp": text}), [("Code/hooks/A.cpp", line) for line in (3, 4, 6)])


class TestFiles(unittest.TestCase):
    def test_a_test_skips_the_optional_check_and_the_fixtures_and_production_does_not(self):
        for path in ("Code/tests/games/copy_flows.cpp", "Code/sync/core/copy_records_tests.cpp"):
            self.assertTrue(set(lint.FOR_TESTS) <= set(lint.tidy_command("native", path)))
        production = lint.tidy_command("native", "Code/sync/core/CopyRecords.cpp")
        self.assertFalse(any(a.startswith("--checks") or "ipa" in a for a in production))


class Arguments(unittest.TestCase):
    def test_the_target_is_the_objects_even_with_shared_sources(self):
        self.assertEqual(lint.target_of(["-c", "-o", "build/sanitize/.objs/GameTests/linux/a.cpp.o"]), "GameTests")
        self.assertEqual(lint.target_of([r"-Fobuild\.objs\SkyrimCoopObjects\windows\a.cpp.obj"]), "SkyrimCoopObjects")
        self.assertIsNone(lint.target_of(["-ICode/sync", "a.cpp"]))

    def test_the_plugins_own_precompiled_header_is_used_once_built(self):
        with tempfile.TemporaryDirectory() as directory, mock.patch.object(lint, "ROOT", Path(directory)):
            command = ["clang-cl", "-YuClientPch.h", "-FIClientPch.h", "-Fobuild/.objs/T/windows/x64/dev/Code/a.cpp.obj"]
            self.assertNotIn("-YuClientPch.h", lint.lint_arguments("plugin", command))
            header = Path(directory) / "build/.objs/T/windows/x64/dev/gens/Code/ClientPch.h.pch"
            header.parent.mkdir(parents=True)
            header.touch()
            arguments = lint.lint_arguments("plugin", command)
        self.assertIn("-YuClientPch.h", arguments)
        self.assertIn(f"-Fp{header}", arguments)

    def test_a_native_file_is_linted_with_what_it_includes_itself(self):
        arguments = lint.lint_arguments("native", ["clang++", "-include", "Code/tests/GamesPch.h", "-ICode/sync", "a.cpp"])
        self.assertEqual(arguments[1:], ["-ICode/sync", "a.cpp"])
        arguments = lint.lint_arguments("native", ["clang-cl", "-YuGamesPch.h", "-FIGamesPch.h", "-FpG.pch", "-Foa.obj", "a.cpp"])
        self.assertFalse(any("Pch" in a or "pch" in a for a in arguments))

    def test_clang_cl_loses_the_pch_and_outputs_and_names_its_sysroot(self):
        package = "/home/u/.xmake/packages/s/spdlog/include"
        arguments = lint.lint_arguments("plugin", ["/x/msvc-bin/clang-cl", "-Zi", "-WX", "-YuClientPch.h", "-FIClientPch.h",
                                         f"-I{package}", "-ICode/engine", "-Fofile.obj", "/Gy", "a.cpp"])
        self.assertEqual(arguments[0], str(lint.LLVM / "clang-cl"))
        self.assertEqual(arguments[1], "/winsysroot")
        self.assertIn("-FIClientPch.h", arguments)
        self.assertIn(f"/external:I{package}", arguments)
        self.assertIn("-ICode/engine", arguments)
        for dropped in ("-Zi", "-WX", "-YuClientPch.h", "-Fofile.obj", "/Gy"):
            self.assertNotIn(dropped, arguments)

    def test_clang_takes_libraries_as_system_headers(self):
        arguments = lint.lint_arguments("native", ["/usr/bin/clang++", "-Werror", "-ICode/external", "a.cpp"])
        self.assertEqual(arguments, [str(lint.LLVM / "clang++"), "-isystemCode/external", "a.cpp"])


class Keys(unittest.TestCase):
    """What a file's result depends on."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        for name, text in (("Code/a/A.cpp", "#include <B.h>\n"), ("Code/b/B.h", '#include "C.h"\n'), ("Code/b/C.h", "int c;\n"),
                           ("Code/b/Pch.h", "int p;\n"), ("Code/a/Other.cpp", "int o;\n"), ("Code/.clang-tidy", "Checks: x\n")):
            self.write(name, text)
        patcher = mock.patch.object(lint, "ROOT", self.root)
        patcher.start()
        self.addCleanup(patcher.stop)

    def write(self, name, text):
        (self.root / name).parent.mkdir(parents=True, exist_ok=True)
        (self.root / name).write_text(text)

    def command(self, file="Code/a/A.cpp", *arguments):
        return {"directory": str(self.root), "file": file, "arguments": ["clang++", *arguments]}

    def keys(self, *commands):
        return lint.Inputs(commands or [self.command("Code/a/A.cpp", "-ICode/b", "-FIPch.h"),
                                        self.command("Code/a/Other.cpp")]).keys()

    def changed(self, name, text):
        """The files a changed file gives a new key."""
        before = self.keys()
        self.write(name, text)
        return [file for file, key in self.keys().items() if before.get(file) != key]

    def test_target_order_does_not_change_the_key_but_include_order_does(self):
        first, second = self.command("Code/a/A.cpp", "-ICode/b", "-ICode/c"), self.command("Code/a/A.cpp", "-DOTHER")
        self.assertEqual(self.keys(first, second), self.keys(second, first))
        self.assertNotEqual(self.keys(first, second), self.keys(first))
        self.assertNotEqual(self.keys(first), self.keys(self.command("Code/a/A.cpp", "-ICode/c", "-ICode/b")))

    def test_a_shared_source_depends_on_each_targets_own_headers(self):
        self.write("Code/c/B.h", "int other;\n")
        commands = [self.command("Code/a/A.cpp", f"-ICode/{folder}") for folder in ("b", "c")]
        self.assertEqual(lint.Inputs(commands).reads("Code/a/A.cpp"), {"Code/a/A.cpp", "Code/c/B.h", "Code/b/B.h", "Code/b/C.h"})
        before = self.keys(*commands)
        self.write("Code/c/B.h", "int changed;\n")
        self.assertNotEqual(before, self.keys(*commands))

    def test_a_changed_header_reaches_its_includers_only(self):
        for header in ("Code/b/C.h", "Code/b/Pch.h"):  # included through another, and forced by the command
            self.assertEqual(self.changed(header, "int d;\n"), ["Code/a/A.cpp"])
        self.assertEqual(self.changed("Code/b/D.h", "int d;\n"), [])

    def test_new_rules_change_every_key(self):
        self.assertEqual(self.changed("Code/.clang-tidy", "Checks: y\n"), ["Code/a/A.cpp", "Code/a/Other.cpp"])

    def test_another_checkout_has_the_same_keys_with_or_without_the_built_header(self):
        def keys():
            return self.keys(self.command("Code/a/A.cpp", f"-I{lint.ROOT}/Code/b"))
        here = keys()
        with tempfile.TemporaryDirectory() as directory:
            there = Path(directory) / "checkout"
            shutil.copytree(self.root, there)
            with mock.patch.object(lint, "ROOT", there):
                self.root = there
                self.assertEqual(here, keys())
        self.assertEqual(self.keys(self.command()), self.keys(self.command("Code/a/A.cpp", "-YuPch.h", f"-Fp{self.root}/x.pch")))

    def test_a_test_is_linted_for_its_own_change_and_a_header_of_the_tests_for_its_first(self):
        self.write("Code/tests/Fake.h", "#include <B.h>\n")
        commands = []
        for name in ("one", "two"):
            self.write(f"Code/tests/{name}.cpp", "#include <Fake.h>\n")
            commands.append(self.command(f"Code/tests/{name}.cpp", "-ICode/tests", "-ICode/b"))
        with mock.patch.object(self, "keys", lambda: lint.Inputs(commands).keys()):
            self.assertEqual(self.changed("Code/b/B.h", "int b;\n"), [])
            self.assertEqual(self.changed("Code/tests/Fake.h", "#include <B.h>\nint f;\n"), ["Code/tests/one.cpp"])
            self.assertEqual(self.changed("Code/tests/two.cpp", "#include <Fake.h>\nint t;\n"), ["Code/tests/two.cpp"])


class Results(unittest.TestCase):
    def test_a_clean_file_is_skipped_until_its_key_changes_and_a_finding_is_not(self):
        with tempfile.TemporaryDirectory() as directory, mock.patch.object(lint, "clean_results", return_value=Path(directory)), \
                mock.patch.object(lint, "ROOT", Path(directory)), \
                mock.patch.object(lint, "lint", side_effect=lambda side, file: ["bad"] if file == "b.cpp" else []) as tool:
            for name in ("a.cpp", "b.cpp"):
                (Path(directory) / name).touch()
            units, room = {("native", "a.cpp"): "1", ("native", "b.cpp"): "2"}, lint.Room(2, 2)
            self.assertEqual(lint.run(units, room), (2, ["bad"]))
            self.assertEqual(lint.run(units, room), (1, ["bad"]))
            self.assertEqual(lint.run(units | {("native", "a.cpp"): "3"}, room), (2, ["bad"]))
            self.assertEqual(tool.call_count, 5)


class Layout(unittest.TestCase):
    def layout(self, path, text):
        with mock.patch.object(lint.Path, "read_text", return_value=text):
            return lint.layout(path)

    def test_an_anonymous_namespace_opened_again_past_comments_is_found(self):
        text = "namespace\n{\nint a;\n} // namespace\n\n// b's\n#if X\n#endif\nnamespace\n{\nint b;\n}\n"
        found = self.layout("Code/sync/a.cpp", text)
        self.assertEqual(len(found), 1)
        self.assertIn("Code/sync/a.cpp:4: ", found[0])
        self.assertIn("[anonymous_reopened]", found[0])

    def test_a_hook_by_trampoline_variable_is_found_outside_the_leftovers(self):
        text = "namespace\n{\nHooks::TrampolineOf<37534> RealX;\n// HOOK_ID(1, a, b)\n}\n"
        found = self.layout("Code/engine/A.cpp", text)
        self.assertEqual(len(found), 1)
        self.assertIn("Code/engine/A.cpp:3: ", found[0])
        self.assertIn("[loose_trampoline]", found[0])
        self.assertEqual(len(self.layout("Code/hooks/Bridges/CrimeBridge.cpp", text)), 1)
        self.assertEqual(self.layout("Code/hooks/Hooks/FunctionHook.h", text), [])
        self.assertEqual(len(self.layout("Code/engine/B.cpp", "void F() { HOOK_ID(1, a, b); }\n")), 1)
        self.assertEqual(self.layout("Code/engine/C.cpp", "struct X : Hooks::Detour<1> {};\n"), [])

    def test_anonymous_namespaces_apart_or_nested_are_not(self):
        apart = "namespace\n{\nint a;\n}\nvoid A::F() {}\nnamespace\n{\nint b;\n}\n"
        named = "namespace\n{\nint a;\n}\nnamespace X\n{\nint b;\n}\n"
        nested = "namespace\n{\nint a;\n}\nnamespace X\n{\nnamespace\n{\nint b;\n}\n}\n"
        comment = "namespace\n{\n// } namespace {\nint a;\n}\n"
        for text in (apart, named, nested, comment):
            self.assertEqual(self.layout("Code/sync/a.cpp", text), [], text)


class Fix(unittest.TestCase):
    def fixed(self, path, text):
        """--fix's output, after checking the check passes on it and a second --fix changes nothing."""
        with mock.patch.object(lint.Path, "read_text", return_value=text):
            once = lint.fix_layout(path)
        with mock.patch.object(lint.Path, "read_text", return_value=once):
            self.assertEqual(lint.fix_layout(path), once)
            self.assertEqual(lint.layout(path), [])
        return once

    def test_reopened_anonymous_namespaces_merge_with_the_comment_inside(self):
        text = "namespace\n{\nint a;\n} // namespace\n\n// b's\nnamespace\n{\nint b;\n} // namespace\n"
        self.assertEqual(self.fixed("Code/sync/a.cpp", text), "namespace\n{\nint a;\n\n// b's\nint b;\n} // namespace\n")

    def test_a_reopening_past_a_directive_is_left_and_reported(self):
        text = "namespace\n{\nint a;\n}\n#if X\nnamespace\n{\nint b;\n}\n#endif\n"
        with mock.patch.object(lint.Path, "read_text", return_value=text):
            self.assertEqual(lint.fix_layout("Code/sync/a.cpp"), text)
            self.assertEqual(len(lint.layout("Code/sync/a.cpp")), 1)


class InterceptsOnlyForward(unittest.TestCase):
    def finding(self, path, line, name):
        return f"{lint.ROOT}/{path}:{line}:6: error: function '{name}' has cognitive complexity of 9 (threshold 5) " \
               f"[readability-function-cognitive-complexity,-warnings-as-errors]\n"

    def test_intercept_has_no_complexity_exceptions(self):
        path = "Code/hooks/Intercepts/Actors.cpp"
        with ran(self.finding(path, 4, "Decides"), returncode=1):
            found = lint.tidy("plugin", path)
        self.assertEqual(len(found), 1)
        self.assertIn("Decides", found[0])

    def test_the_intercept_cap_only_applies_to_intercepts(self):
        with ran(self.finding("Code/engine/Actor.h", 3, "Next"), returncode=1):
            self.assertEqual(lint.tidy("native", "Code/hooks/Intercepts/Actors.cpp"), [])


if __name__ == "__main__":
    unittest.main()
