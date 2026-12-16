"""Catch2 can finish a case before discovering its later sections, for example on an early return."""
import re
import sys
from collections import defaultdict
from pathlib import Path

CASE = re.compile(r"^(?:TEMPLATE_)?TEST_CASE(?:_METHOD)?\s*\(")
SECTION = re.compile(r"^\s*(?:DYNAMIC_)?SECTION\s*\(")


def visited(logs):
    hits = defaultdict(set)
    for log in logs:
        for entry in log:
            if entry.startswith("Visited "):
                filename, _, number = entry.removeprefix("Visited ").rstrip().rpartition(":")
                if not filename or not number.isdecimal():
                    raise SystemExit(f"Invalid Catch2 section record: {entry.strip()}")
                hits[Path(filename.replace("\\", "/"))].add(int(number))
    return hits


def sections(source, hits):
    # The compiler can attribute a multi-line TEST_CASE to its opening or closing line.
    # Require a hit on the case itself so platform-specific cases can stay unbuilt.
    start = None
    active = False
    for number, line in enumerate(source, 1):
        if CASE.match(line.lstrip()):
            start = number
            active = False
        elif start and line.lstrip().startswith("{"):
            active = any(n in hits for n in range(start, number))
            start = None
        elif line.startswith("}"):
            active = False
        elif active and SECTION.match(line):
            yield number


def main(files):
    def lines(path):
        with Path(path).open(encoding="utf-8", errors="replace") as log:
            yield from log

    expected = missed = 0
    for source, hits in visited(lines(path) for path in files).items():
        for number in sections(source.read_text(encoding="utf-8").splitlines(), hits):
            expected += 1
            if number not in hits:
                missed += 1
                print(f"{source}:{number}: error: Catch2 skipped a section. Check for an early return.")
    if not expected:
        raise SystemExit("No Catch2 sections recorded in the test logs")
    print(f"Catch2 visited {expected - missed}/{expected} section sites in the registered cases")
    return int(bool(missed))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
