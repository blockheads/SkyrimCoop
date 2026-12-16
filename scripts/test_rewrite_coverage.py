"""Small, in-memory fixtures for the rewrite acceptance inventory."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_game_requirements import check_rule_links, check_titles, listing  # noqa: E402
import rewrite_coverage as coverage  # noqa: E402


class Coverage(unittest.TestCase):
    def test_every_rule_needs_a_case_but_engine_observations_are_optional(self):
        known = {"req:features/a:R2", "req:features/a:E1"}
        check_rule_links(known, ["req:features/a:R2"])
        with self.assertRaisesRegex(SystemExit, "features/a:R2"):
            check_rule_links(known, ["req:features/a:E1"])
        with self.assertRaisesRegex(SystemExit, "Unknown"):
            check_rule_links(known, ["req:features/a:R9"])

    def test_visible_cases_must_reach_the_current_binary(self):
        files = {
            "old.cpp": 'TEST_CASE("A")\nTEST_CASE("Slow", "[.slow]")',
            "mounts/seat.cpp": 'SCENARIO_METHOD(Riders, "A second rider")',
        }
        check_titles(files, {"A", "Scenario: A second rider"})
        with self.assertRaisesRegex(SystemExit, "mounts/seat.cpp:1"):
            check_titles(files, {"A"})
        with self.assertRaisesRegex(SystemExit, "Deleted"):
            check_titles(files, {"A", "Scenario: A second rider", "Deleted"})

    def test_case_and_scenario_cannot_register_the_same_title(self):
        files = {"first.cpp": 'SCENARIO("A")', "second.cpp": 'TEST_CASE("Scenario: A")'}
        with self.assertRaisesRegex(SystemExit, "first.cpp:1.*second.cpp:1"):
            check_titles(files, {"Scenario: A"})

    def test_title_from_the_executable_is_utf8(self):
        command = r'import sys; sys.stdout.buffer.write(b"Bj\xc3\xb6rn\r\n"); sys.exit(1)'
        names = listing(sys.executable, "-c", command)
        self.assertEqual(names, ["Björn"])
        check_titles({"actors.cpp": 'TEST_CASE("Björn")'}, set(names))

    def test_only_a_recursive_glob_includes_nested_cases(self):
        cases = {"first.cpp", "actors/second.cpp"}
        flat = 'target("GameTests") add_files("*.cpp") target_end()'
        self.assertEqual(coverage.selected(flat, cases), {"first.cpp"})
        self.assertEqual(coverage.selected(flat.replace("*.cpp", "**.cpp"), cases), cases)

    def test_moved_overwritten_hidden_and_parked_cases(self):
        old = coverage.index(coverage.declarations("gone.cpp", 'SCENARIO("Moved")\nTEST_CASE("Removed")'))
        old.update(coverage.index(coverage.declarations("park.cpp", 'SCENARIO("Parked")')))
        files = {"new.cpp": r'''
            // TEST_CASE("Removed")
            /* SCENARIO("Removed") */
            TEST_CASE_METHOD(
                Fixture, "Moved", "[tag]"
                "[req:features/items:R1]")
            TEST_CASE("Hidden", "[.slow]")
        ''', "park.cpp": 'TEST_CASE("Parked")'}
        lua = '''target("GameTests")
            -- add_files("park.cpp")
            add_files("../fake/Fixture.cpp", "new.cpp")
            target_end()
            target("Other")
            add_files("park.cpp")
            target_end()'''
        active, parked, displaced = coverage.inventory(old, files, coverage.selected(lua, files))
        self.assertEqual(displaced, {"Removed", "Moved"})
        self.assertEqual(active["Moved"].where, "new.cpp:4")
        self.assertEqual(active["Moved"].tags, {"tag", "req:features/items:R1"})
        self.assertEqual([coverage.classify(n, active, parked, {})[0]
                          for n in ("Moved", "Removed", "Hidden", "Parked")],
                         ["same-name", "missing", "skipped", "skipped"])
        files["gone.cpp"] = 'TEST_CASE("Unrelated")'
        self.assertEqual(coverage.inventory(old, files, files)[2], displaced)

    def test_ids_inherited_and_checked_by_continuations(self):
        ids, bullets, filters = coverage.documents({"features/a": '''## From the general rules
- **One rider** only.
## Requirements
- **R1. Ride**
Checked by: `GameTests "[a][b]"` (movement), `"[c]"`, `UnitTests "[d]"`, `"[e]"`.
## Engine facts
- **E2. Seat**
'''})
        self.assertEqual(ids, {"features/a:R1", "features/a:E2"})
        self.assertEqual(bullets, {"features/a#One rider": set()})
        self.assertEqual(filters, {("features/a", "[a][b]"), ("features/a", "[c]")})

    def test_checked_by_heading_collects_only_the_documented_filters(self):
        _, _, filters = coverage.documents({"party/payment": '''Before `GameTests "[ignored]"`
## Checked by
- Use `GameTests "[req:party/payment:R1]"`.
## Engine facts
See `GameTests "[ignored]"`.'''})
        self.assertEqual(filters, {("party/payment", "[req:party/payment:R1]")})

    def test_inherited_rule_must_match_one_of_the_bullets_citations(self):
        item = "See [speech](speech.md#lines)\n R2 to R4 and [paid](../party/gold.md) R1, R3."
        cited = coverage.cited_rules("features/hire", item)
        self.assertEqual(cited, {"features/speech:R2", "features/speech:R3", "features/speech:R4",
                                 "party/gold:R1", "party/gold:R3"})
        case = 'TEST_CASE("Offer", "[req:features/speech:R3][req:party/gold:R2]")'
        active = coverage.index(coverage.declarations("talk.cpp", case))
        args = (set(), active, cited | {"party/gold:R2"}, {"features/hire#Offer": cited})
        row = "inherited\tfeatures/speech:R3\tfeatures/hire#Offer\tOffer\tAll see the hire option"
        coverage.reviewed([row], *args)
        with self.assertRaisesRegex(ValueError, "cites"):
            coverage.reviewed([row.replace("features/speech:R3", "party/gold:R2")], *args)

    def test_review_requires_a_live_tagged_destination_or_explicit_reason(self):
        active = coverage.index(coverage.declarations("new.cpp", 'TEST_CASE("New", "[req:x:R1]")'))
        row = "replaced\tx:R1\tOld\tNew\tChecks both orders"
        args = ({"Old"}, active, {"x:R1", "x:E2"}, set())
        self.assertEqual(coverage.reviewed([row], *args)["Old"][0], "replaced")
        for bad in ([row, row], [row.replace("R1", "E2")], [row.replace("New", "Gone")],
                    [row.replace("Old", "Typo")], ["retired\t-\tOld\t-\t"]):
            with self.assertRaises(ValueError):
                coverage.reviewed(bad, *args)
        # An archive has no old checkout, but stale destinations must still fail.
        coverage.reviewed([row], None, *args[1:])
        with self.assertRaises(ValueError):
            coverage.reviewed([row.replace("New", "Gone")], None, *args[1:])
        for state in ("retired", "engine-only"):
            links = coverage.reviewed([f"{state}\t-\tOld\t-\tSee fixture"], *args)
            self.assertEqual(coverage.classify("Old", active, {}, links)[0], state)

    def test_unsupported_inputs_fail_loudly(self):
        with self.assertRaises(ValueError):
            coverage.selected('target("GameTests") add_files(files) target_end()', {})
        with self.assertRaises(ValueError):
            list(coverage.declarations("bad.cpp", "SCENARIO(COMPUTED_NAME)"))
        with self.assertRaises(ValueError):
            coverage.index(coverage.declarations("dup.cpp", 'TEST_CASE("A")\nSCENARIO("A")'))


if __name__ == "__main__":
    unittest.main()
