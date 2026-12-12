"""lint.py reads the tools' findings in our files only, and gives the tools a command they can run."""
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
            self.assertEqual(lint.tidy("Code/sync/core/World.cpp"),
                             ["Code/sync/core/World.cpp:12: x [misc-const-correctness]"])

    def test_a_library_header_warning_is_not_ours(self):
        with ran("/home/u/.xmake/packages/s/spdlog/include/a.h:1:1: warning: y [bugprone-x]\n"):
            self.assertEqual(lint.tidy("Code/sync/core/World.cpp"), [])

    def test_a_file_the_tools_cannot_read_fails(self):
        with ran("error: unable to read PCH file x.pch [clang-diagnostic-error]\n"):
            self.assertEqual(len(lint.tidy("Code/a.cpp")), 1)

    def test_a_tool_that_dies_is_not_clean(self):
        with ran("", returncode=-9):
            self.assertEqual(len(lint.tidy("Code/a.cpp")), 1)
        with ran("", returncode=1):
            self.assertEqual(len(lint.tidy("Code/a.cpp")), 1)
            self.assertEqual(len(lint.query("Code/a.cpp")), 1)

    def test_only_library_warnings_are_clean_and_a_library_compile_error_is_not(self):
        library = "/home/u/.xmake/packages/s/spdlog/include/a.h:1:1: "
        with ran(library + "error: y [clang-analyzer-x,-warnings-as-errors]\n", returncode=1):
            self.assertEqual(lint.tidy("Code/a.cpp"), [])
        with ran(library + "error: no member named 'x' [clang-diagnostic-error]\n", returncode=1):
            self.assertEqual(len(lint.tidy("Code/a.cpp")), 1)

    def test_an_ast_rule_binding_in_clangs_format_is_found(self):
        with ran('Code/sync/a_tests.cpp:7:5: note: "hand_scoped" binds here\n'):
            self.assertIn("Code/sync/a_tests.cpp:7: ", lint.query("Code/sync/a_tests.cpp")[0])

    def test_an_ast_rule_binding_is_found_and_inner_names_are_not(self):
        output = ('Code/engine/A.cpp(7,5): note: "hand_scoped" binds here\n'
                  'Code/engine/A.cpp(7,5): note: "first" binds here\n')
        with ran(output):
            found = lint.query("Code/engine/A.cpp")
        self.assertEqual(len(found), 1)
        self.assertIn("Code/engine/A.cpp:7: a thread-local set and put back by hand", found[0])


class TestFiles(unittest.TestCase):
    def test_a_test_skips_the_optional_check_and_production_does_not(self):
        for path in ("Code/tests/games/copy_flows.cpp", "Code/sync/core/copy_records_tests.cpp"):
            self.assertIn(f"--checks={lint.TEST_CHECKS}", lint.tidy_command(path))
        self.assertFalse(any(a.startswith("--checks") for a in lint.tidy_command("Code/sync/core/CopyRecords.cpp")))


class Arguments(unittest.TestCase):
    def test_rewrite_scope_follows_the_object_target_even_with_shared_sources(self):
        for target in ("SkyrimCoopRules", "SkyrimCoopSync", "SkyrimSaveTransfer", "SkyrimEncoding",
                       "UnitTests", "HostAuthorityTests", "GameTests", "TPTests"):
            self.assertTrue(lint.rewrite_unit(["-o", f"build/sanitize/.objs/{target}/linux/a.cpp.o"]))
        self.assertTrue(lint.rewrite_unit([r"-Fobuild\.objs\GameTests\windows\a.cpp.obj"]))
        self.assertFalse(lint.rewrite_unit(["-ICode/sync", "build/.objs/Plugin/linux/a.cpp.o"]))
        self.assertFalse(lint.rewrite_unit(["build/.objs/GameTestsLegacy/linux/a.cpp.o"]))
        for target in ("SkyrimCoopObjects", "SkyrimCoopPlugin", "SkyrimCoopLoader"):
            args = [f"-Fobuild/.objs/{target}/windows/a.cpp.obj"]
            self.assertTrue(lint.rewrite_unit(args, plugin=True))
            self.assertFalse(lint.rewrite_unit(args))
        self.assertFalse(lint.rewrite_unit(["build/.objs/GameTests/linux/a.cpp.o"], plugin=True))

    def test_clang_cl_loses_the_pch_and_outputs_and_names_its_sysroot(self):
        package = "/home/u/.xmake/packages/s/spdlog/include"
        arguments = lint.lint_arguments(["/x/msvc-bin/clang-cl", "-Zi", "-WX", "-YuClientPch.h", "-FIClientPch.h",
                                         f"-I{package}", "-ICode/engine", "-Fofile.obj", "/Gy", "a.cpp"])
        self.assertEqual(arguments[0], str(lint.LLVM / "clang-cl"))
        self.assertEqual(arguments[1], "/winsysroot")
        self.assertIn("-FIClientPch.h", arguments)
        self.assertIn(f"/external:I{package}", arguments)
        self.assertIn("-ICode/engine", arguments)
        for dropped in ("-Zi", "-WX", "-YuClientPch.h", "-Fofile.obj", "/Gy"):
            self.assertNotIn(dropped, arguments)

    def test_clang_takes_libraries_as_system_headers(self):
        arguments = lint.lint_arguments(["/usr/bin/clang++", "-Werror", "-ICode/external", "a.cpp"])
        self.assertEqual(arguments, [str(lint.LLVM / "clang++"), "-isystemCode/external", "a.cpp"])


class Cache(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        (root / "Code/a").mkdir(parents=True)
        (root / "Code/b").mkdir()
        (root / "Code/a/A.cpp").write_text('#include <B.h>\n')
        (root / "Code/b/B.h").write_text('#include "C.h"\n')
        (root / "Code/b/C.h").write_text("int c;\n")
        (root / "Code/b/Pch.h").write_text("int p;\n")
        (root / "Code/a/Other.cpp").write_text("int o;\n")
        self.root = root
        for name, value in (("ROOT", root), ("RULES", root / "rules.txt")):
            patcher = mock.patch.object(lint, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        (root / "rules.txt").write_text("match x")

    def inputs(self):
        return lint.Inputs([{"directory": str(self.root), "file": "Code/a/A.cpp",
                             "arguments": ["clang++", "-ICode/b", "-include", "Code/b/Pch.h"]},
                            {"directory": str(self.root), "file": "Code/a/Other.cpp", "arguments": ["clang++"]}])

    def key(self):
        return self.inputs().key("Code/a/A.cpp")

    def test_a_forced_include_changes_the_key(self):
        before = self.key()
        (self.root / "Code/b/Pch.h").write_text("int q;\n")
        self.assertNotEqual(before, self.key())

    def test_a_changed_header_reaches_its_includers_only(self):
        known = ["Code/a/A.cpp", "Code/a/Other.cpp"]
        self.assertEqual(lint.affected_files(known, {"Code/b/C.h"}, self.inputs()), ["Code/a/A.cpp"])
        self.assertEqual(lint.affected_files(known, {"Code/a/Other.cpp", "docs/x.md"}, self.inputs()),
                         ["Code/a/Other.cpp"])

    def test_a_header_it_includes_through_another_changes_the_key(self):
        before = self.key()
        (self.root / "Code/b/C.h").write_text("int d;\n")
        self.assertNotEqual(before, self.key())

    def test_a_header_it_does_not_include_leaves_the_key(self):
        before = self.key()
        (self.root / "Code/b/D.h").write_text("int d;\n")
        self.assertEqual(before, self.key())

    def test_new_rules_change_the_key(self):
        before = self.key()
        (self.root / "rules.txt").write_text("match y")
        self.assertNotEqual(before, self.key())

    def test_jobs_follow_free_memory(self):
        with mock.patch.object(lint.Path, "read_text", return_value="MemAvailable:    3145728 kB\n"):
            self.assertEqual(lint.jobs(), 2)  # 3 GB at 1.2 GB a job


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
        self.assertEqual(self.layout("Code/hooks/Bridges/CrimeBridge.cpp", text), [])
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


class CopyDecidesNothing(unittest.TestCase):
    """Rule 3: Code/hooks/Copy/'s functions stay under the complexity cap, but for the listed ones."""

    def finding(self, path, line, name):
        return f"{lint.ROOT}/{path}:{line}:6: error: function '{name}' has cognitive complexity of 9 (threshold 5) " \
               f"[readability-function-cognitive-complexity,-warnings-as-errors]\n"

    def test_a_new_function_over_the_cap_is_found(self):
        path = "Code/hooks/Copy/CombatGroups.cpp"
        listed = "".join(self.finding(path, 1, name) for name in lint.COPY_DECIDES[path])
        with ran(listed + self.finding(path, 2, "Decides"), returncode=1):
            found = lint.tidy(path)
        self.assertEqual(len(found), 1)
        self.assertIn("Decides", found[0])

    def test_a_listed_function_under_the_cap_must_leave_the_list(self):
        path = "Code/hooks/Copy/CombatGroups.cpp"
        with ran(""):
            found = lint.tidy(path)
        self.assertEqual(len(found), len(lint.COPY_DECIDES[path]))
        self.assertTrue(all("take it off COPY_DECIDES" in hit for hit in found))

    def test_a_header_outside_copy_is_not_capped(self):
        with ran(self.finding("Code/hooks/CopyCombat.h", 3, "Next"), returncode=1):
            self.assertEqual(lint.tidy("Code/hooks/Copy/Hits.cpp"), [])

    def test_a_hook_is_named_by_its_struct(self):
        with tempfile.TemporaryDirectory() as directory, mock.patch.object(lint, "ROOT", Path(directory)):
            source = Path(directory) / "Code/hooks/Copy/X.cpp"
            source.parent.mkdir(parents=True)
            source.write_text("struct A : Hooks::OnCopy<1>\n{\n    static void Hook();\n};\nstruct B\n{\n    static void Hook();\n};\n")
            self.assertEqual(lint.copy_function("Code/hooks/Copy/X.cpp", 3, "function 'Hook' has cognitive complexity"), "A::Hook")
            self.assertEqual(lint.copy_function("Code/hooks/Copy/X.cpp", 7, "function 'Hook' has cognitive complexity"), "B::Hook")
            self.assertEqual(lint.copy_function("Code/hooks/Copy/X.cpp", 7, "function 'Put' has cognitive complexity"), "Put")


if __name__ == "__main__":
    unittest.main()
