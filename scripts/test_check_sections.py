import unittest
from pathlib import Path

from check_sections import sections, visited


class SectionCoverage(unittest.TestCase):
    def test_an_early_return_is_visible_even_after_repeated_visits(self):
        source = [
            'TEST_CASE_METHOD(Fixture, "registered")',
            '{',
            '    SECTION("first") { return; }',
            '    SECTION("never reached") {}',
            '}',
            'TEST_CASE("other platform")',
            '{',
            '    SECTION("inactive") {}',
            '}',
        ]
        hits = visited([["Visited Code/tests/f.cpp:1\n", "Visited Code/tests/f.cpp:3\n"] * 2])
        lines = hits[Path("Code/tests/f.cpp")]
        self.assertEqual(set(sections(source, lines)) - lines, {4})

    def test_multiline_case_on_either_compiler(self):
        source = ['TEST_CASE("a",', '          "[save]")', '{', '    SECTION("b") {}', '}']
        for opening in (1, 2):
            self.assertEqual(list(sections(source, {opening})), [4])
            self.assertEqual(list(sections(["    " + line for line in source], {opening})), [4])

    def test_nested_sections_and_windows_paths(self):
        rows = visited([[r"Visited C:\coop\Code\tests\f.cpp:3", "noise", "Visited C:/coop/Code/tests/f.cpp:1"]])
        lines = rows[Path("C:/coop/Code/tests/f.cpp")]
        self.assertEqual(lines, {1, 3})
        source = ['TEST_CASE("a")', '{', '    SECTION("b")', '    {', '        DYNAMIC_SECTION(index) {}', '    }', '}']
        self.assertEqual(set(sections(source, lines)) - lines, {5})
