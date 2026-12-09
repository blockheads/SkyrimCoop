#!/usr/bin/env python3
"""The encoding layout's moves (docs/design/encoding-layout.md, "The work", PR 1), by git mv so history follows.

  Code/encoding/Structs/<Feature>Messages.h  -> Code/encoding/Messages/   (what has an opcode)
  Code/encoding/Structs/<the rest>.h         -> Code/encoding/Values/     (what bodies' fields are made of)
  the ten headers no message names           -> Code/sync/<feature>/      (record parts, a saved blob, an enum)
  their six TPTests cases                    -> Code/sync/<feature>/<name>_tests.cpp (UnitTests)

Rerunnable: a move whose source is gone is skipped, so after merging a branch written against the old paths, run it
again: its new Structs/ files move, and its includes and path mentions of a moved header are rewritten. It changes no
code but include strings, path mentions, and the includes encoding and TPTests can no longer see (a sync header).

  scripts/encoding_layout_move.py
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODE = ROOT / "Code"
STRUCTS = CODE / "encoding/Structs"

# Headers no message names, to the sync folder beside their writer (the audit's "What no message names").
TO_SYNC = {
    "ActorAiState": "actorstate", "ActorStatePart": "actorstate", "Factions": "actorstate", "Faction": "actorstate",
    "ItemsPart": "core", "SystemQuestState": "core", "RidePart": "mounts", "CastPart": "magic",
    "RagdollPart": "physics", "WeaponState": "animation",
}

# TPTests cases of what moved to sync, by title, to a unit test beside the part; the new file's head.
TESTS = {
    "actorstate/actor_ai_state_tests.cpp": (
        "#include <actorstate/ActorAiState.h>\n#include <Messages/CharacterMessages.h>\n#include <Wire/Buffer.h>\n"
        "#include <Wire/RequestMessageFactory.h>\n\n#include <catch2/catch.hpp>\n\nusing Wire::Buffer;\n",
        ["An actor's AI state carries what it looks at for each reason, as a part of its record",
         "An actor's AI state carries its furniture, combat group and targets, and their absence"]),
    "actorstate/actor_state_part_tests.cpp": (
        "#include <actorstate/ActorStatePart.h>\n\n#include <catch2/catch.hpp>\n",
        ["An actor state part round-trips with its noise and alpha"]),
    "mounts/ride_part_tests.cpp": (
        "#include <mounts/RidePart.h>\n\n#include <catch2/catch.hpp>\n",
        ["A passenger's ride part names its horse"]),
    "magic/cast_part_tests.cpp": (
        "#include <magic/CastPart.h>\n\n#include <catch2/catch.hpp>\n",
        ["A cast part carries each source's held cast, and a cleared one"]),
    "physics/ragdoll_part_tests.cpp": (
        "#include <physics/RagdollPart.h>\n\n#include <catch2/catch.hpp>\n",
        ["A ragdoll part carries every body's rest and its time"]),
}
TPTESTS = CODE / "tests/encoding.cpp"

# Where path mentions are rewritten (not the RE journal, the generated reference, progress.md, nor the plans written
# against the old paths).
TEXT_GLOBS = ("scripts/**/*.py", "scripts/**/*.sh", "Code/**/xmake.lua", "Code/**/.clang-tidy", "docs/**/*.md",
              "*.md", ".claude/**/*.md", ".claude/**/*.py")
TEXT_SKIP = ("docs/re/journal/", "docs/re/ENGINE_REFERENCE.md", "docs/progress.md", "docs/design/encoding-layout.md",
             "docs/design/refactor-plan.md", "scripts/encoding_layout_move.py", "scripts/engine_split_move.py")
# Folder mentions no file rule catches.
TEXT_FIXED = {
    "Code/encoding/Structs/<Feature>Messages.h": "Code/encoding/Messages/<Feature>Messages.h",
    "Code/encoding/Structs/*Messages.h": "Code/encoding/Messages/*Messages.h",
}


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True).stdout


def home(name: str) -> str:
    """Where a Structs/ header goes, as its path under Code/."""
    if name in TO_SYNC:
        return f"sync/{TO_SYNC[name]}/{name}.h"
    return f"encoding/{'Messages' if name.endswith('Messages') else 'Values'}/{name}.h"


def moved() -> dict[str, str]:
    """Every header name whose home exists: the moves of this run and of earlier runs."""
    names = set(TO_SYNC) | {p.stem for p in STRUCTS.glob("*.h")}
    names |= {p.stem for d in ("Messages", "Values") for p in (CODE / "encoding" / d).glob("*.h")}
    return {n: home(n) for n in sorted(names) if (CODE / home(n)).is_file()}


def move_files() -> int:
    count = 0
    for path in sorted(STRUCTS.glob("*")) if STRUCTS.is_dir() else []:
        if path.suffix != ".h":
            sys.exit(f"{path.relative_to(ROOT)}: not a header, its home is not decided")
        (CODE / home(path.stem)).parent.mkdir(parents=True, exist_ok=True)
        git("mv", str(path.relative_to(ROOT)), f"Code/{home(path.stem)}")
        count += 1
    return count


def code_files() -> list[Path]:
    return [p for p in CODE.rglob("*") if p.is_file() and p.suffix in (".h", ".cpp", ".inl", ".hpp")]


def rewrite_includes(homes: dict[str, str]) -> int:
    """<Structs/X.h> and <encoding/Structs/X.h> to the new include name; in encoding and TPTests, which cannot see sync,
    an include of a header now in sync is deleted (none of them names it: the audit's reachability walk)."""
    pattern = re.compile(r'(#\s*include\s*[<"])(encoding/)?Structs/(\w+)\.h([>"])')
    blind = re.compile(r'^\s*#\s*include\s*[<"](?:encoding/)?(?:Structs|' + "|".join(sorted(set(TO_SYNC.values())))
                       + r')/(' + "|".join(TO_SYNC) + r')\.h[>"][^\n]*\n', re.M)
    changed = 0
    for path in code_files():
        text = path.read_text(errors="surrogateescape")
        new = text
        if path.is_relative_to(CODE / "encoding") or path.parent == CODE / "tests" and path.name.startswith("encoding"):
            new = blind.sub("", new)

        def to(m: re.Match) -> str:
            name = m.group(3)
            if name not in homes:
                return m.group(0)
            target = homes[name]
            include = target.split("/", 1)[1]  # its path under its layer's root
            if m.group(2) and target.startswith("encoding/"):
                include = target  # DateTime.h names the layer
            return m.group(1) + include + m.group(4)

        new = pattern.sub(to, new)
        if new != text:
            path.write_text(new, errors="surrogateescape")
            changed += 1
    return changed


def rewrite_mentions(homes: dict[str, str]) -> int:
    """Code/encoding/Structs/X[.h], encoding/Structs/X[.h] and Structs/X[.h] in build files, scripts and docs. A stem
    (source_tags.py's keys) is rewritten too; another extension (a .cpp deleted long ago) is left."""
    pattern = re.compile(r"(?<![\w/])(Code/)?(encoding/)?Structs/(\w+)(\.h)?(?![\w.]|\.\w)")

    def to(m: re.Match) -> str:
        code, layer, name, ext = m.group(1) or "", m.group(2), m.group(3), m.group(4) or ""
        if name not in homes:
            return m.group(0)
        target = homes[name][: -len(".h")]
        if not layer:
            target = target.split("/", 1)[1]
            if code:
                return m.group(0)  # Code/Structs/: not a path of ours
        return code + target + ext

    changed = 0
    for glob in TEXT_GLOBS:
        for path in ROOT.glob(glob):
            relative = path.relative_to(ROOT).as_posix()
            if not path.is_file() or relative.startswith(TEXT_SKIP):
                continue
            text = path.read_text(errors="surrogateescape")
            new = pattern.sub(to, text)
            for old, fixed in TEXT_FIXED.items():
                new = new.replace(old, fixed)
            if relative == "scripts/coop_harness/source_tags.py":
                new = re.sub(r'^(\s*)"Code/encoding/Structs": (.*)$',
                             r'\1"Code/encoding/Messages": \2\n\1"Code/encoding/Values": \2', new, flags=re.M)
                new = new.replace("# Code/encoding/Structs\n", "# Code/encoding/Messages, Values and the parts in sync\n")
            if new != text:
                path.write_text(new, errors="surrogateescape")
                changed += 1
    return changed


def move_tests() -> int:
    """Cut each case by title from TPTests (its block to the closing brace at column 0, and one blank line after) and
    append it to its unit test, made with its head if new."""
    text = TPTESTS.read_text()
    count = 0
    for target, (head, titles) in TESTS.items():
        cut = []
        for title in titles:
            m = re.search(r'^TEST_CASE\("' + re.escape(title) + r'".*?^\}\n(\n)?', text, re.M | re.S)
            if not m:
                continue
            cut.append(m.group(0).rstrip("\n") + "\n")
            text = text[: m.start()] + text[m.end():]
            count += 1
        if not cut:
            continue
        path = CODE / "sync" / target
        body = path.read_text() if path.is_file() else head
        path.write_text(body + "\n" + "\n".join(cut))
        git("add", str(path.relative_to(ROOT)))
    TPTESTS.write_text(text)
    return count


def main() -> int:
    files = move_files()
    homes = moved()
    included = rewrite_includes(homes)
    tests = move_tests()
    mentioned = rewrite_mentions(homes)
    if STRUCTS.is_dir() and not any(STRUCTS.iterdir()):
        STRUCTS.rmdir()
    print(f"{files} moved, includes rewritten in {included} files, {tests} test cases moved, paths in {mentioned}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
