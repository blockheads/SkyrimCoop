#!/usr/bin/env python3
"""Two ratchets on copies (docs/design/ownership.md): each count may only go down; lower its limit when it does.

1. The reads of an actor's copy flag in Code/hooks outside the copy place: a hook is split by its actor's side
   (Hooks/Sides.h); the registration reads the flag once (SideOf, Hooks/Sides.cpp) and Code/hooks/Copy acts for a
   copy, neither counted.
2. Rule 1 of the two copy folders: features never mention copies. Every mention that asks or names an actor's side
   (the flag, CopyActor/CopyRef/OwnedActor/OwnedRef, RemoteComponent/LocalComponent, the Copy()/Own() proofs) outside
   the places that are about copies: Code/sync/copy, Code/sync/core (the pipe and the proofs), Code/hooks/Copy and
   the hooks' split (Hooks/Sides, ActorTokens.h). Unit tests and the harness are not counted.
   Sync features must stay at zero even when the legacy count drops.
    scripts/check_copy_flag.py           # fails above a limit
    scripts/check_copy_flag.py --list    # every read and mention
"""
import re
import sys
from pathlib import Path

LIMIT = 49  # 57 on feature/ownership 982a61cad; the reference hooks split (OnNotCopy) took 7
SIDE_LIMIT = 255  # After retiring the old sync features: 243 in hooks, 12 in plugin.
ROOT = Path(__file__).resolve().parent.parent
CODE = ROOT / "Code"
READ = re.compile(r"(?:->|\.)\s*(?:IsCopy|IsLocal|IsLocalPlayer|IsOtherPlayer)\(\)")
SIDE = re.compile(r"\b(?:IsCopy|IsActorCopy|IsLocal|IsLocalPlayer|IsOtherPlayer|CopyActor|CopyRef|OwnedActor|OwnedRef|"
                  r"RemoteComponent|LocalComponent)\b|(?:->|\.)(?:Copy|Own)\(")
COPY_PLACES = ("sync/copy/", "sync/core/", "hooks/Copy/", "hooks/Hooks/Sides.", "hooks/ActorTokens.h")
COMMENT = re.compile(r"//.*")


def lines(paths):
    for path in paths:
        for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            yield path, number, line


def sources(folder):
    return [path for path in sorted(folder.rglob("*")) if path.suffix in (".h", ".cpp")]


def reads(root=ROOT):
    hooks = root / "Code" / "hooks"
    paths = [path for path in sources(hooks) if path != hooks / "Hooks" / "Sides.cpp" and hooks / "Copy" not in path.parents]
    for path, number, line in lines(paths):
        for _ in READ.finditer(line):
            yield f"{path.relative_to(root)}:{number}: {line.strip()}"


def is_feature(relative):
    """A file rule 1 holds to: sync, hooks, engine or plugin code that is not about copies and is not a unit test."""
    return (relative.split("/")[0] in ("sync", "hooks", "engine", "plugin") and not relative.endswith("_tests.cpp")
            and not relative.startswith(COPY_PLACES))


def mentions(root=ROOT):
    code = root / "Code"
    paths = [path for path in sources(code) if is_feature(path.relative_to(code).as_posix())]
    for path, number, line in lines(paths):
        for _ in SIDE.finditer(COMMENT.sub("", line)):
            yield f"{path.relative_to(root).as_posix()}:{number}: {line.strip()}"


def ratchet(name, found, limit, advice):
    print(f"{name}: {len(found)} (limit {limit})")
    if len(found) > limit:
        print(advice, file=sys.stderr)
        return 1
    if len(found) < limit:
        print(f"fewer: lower its limit in {Path(__file__).relative_to(ROOT)} to {len(found)}")
    return 0


def main(root=ROOT):
    flag, side = list(reads(root)), list(mentions(root))
    sync = [hit for hit in side if hit.startswith("Code/sync/")]
    if "--list" in sys.argv:
        print("\n".join(flag + side))
    failed = ratchet("copy flag reads in Code/hooks outside Copy/", flag, LIMIT,
                     "a new read of the copy flag: split the hook by its side instead (Hooks/Sides.h)")
    failed |= ratchet("side mentions in features", side, SIDE_LIMIT,
                      "a feature names a copy: what a copy does goes to Code/hooks/Copy, what decides it to Code/sync/copy")
    failed |= ratchet("side mentions in sync features", sync, 0, "move copy decisions to Code/sync/copy")
    return failed


if __name__ == "__main__":
    sys.exit(main())
