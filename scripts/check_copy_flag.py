#!/usr/bin/env python3
"""Counts the reads of an actor's copy flag in Code/engine (docs/design/ownership.md, phase 5), Actor::Ask's own included.

A hook asks the actor (Actor::Ask<Call>) and each side answers, instead of the hook reading the flag. The count may
only go down: lower LIMIT when it does.
    scripts/check_copy_flag.py           # fails above LIMIT
    scripts/check_copy_flag.py --list    # every read
"""
import re
import sys
from pathlib import Path

LIMIT = 97
ROOT = Path(__file__).resolve().parent.parent
ENGINE = ROOT / "Code" / "engine"
READ = re.compile(r"(?:->|\.)\s*(?:IsCopy|IsLocal|IsLocalPlayer|IsOtherPlayer)\(\)")


def reads():
    for path in sorted(ENGINE.rglob("*")):
        if path.suffix not in (".h", ".cpp"):
            continue
        for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            for _ in READ.finditer(line):
                yield f"{path.relative_to(ROOT)}:{number}: {line.strip()}"


def main():
    found = list(reads())
    if "--list" in sys.argv:
        print("\n".join(found))
    print(f"copy flag reads in Code/engine: {len(found)} (limit {LIMIT})")
    if len(found) > LIMIT:
        print("a new read of the copy flag: answer it with Actor::Ask<Call> instead", file=sys.stderr)
        return 1
    if len(found) < LIMIT:
        print(f"fewer reads: lower LIMIT in {Path(__file__).relative_to(ROOT)} to {len(found)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
