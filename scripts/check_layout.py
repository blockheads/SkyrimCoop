#!/usr/bin/env python3
"""Checks the layers in docs/architecture.md: plugin -> hooks -> engine, hooks -> sync, and sync's feature folders.

A file's folder is its place: Code/plugin, Code/hooks, Code/engine, Code/harness, Code/sync/<feature>. This reads
every file's includes and prints what breaks the rules: the engine using anything of ours, core using a feature, sync
using the engine or hooks, two features using each other. An engine file naming our hooks' words (Hooks::, World,
Copy::, ...) fails too: a forced header (the PCH) reaches it with no include. So does an include string that two
layers both answer (the include roots are flat).
--strict fails on the rules marked "must be 0" and on a sync file outside a feature folder (scripts/check.sh runs it).
Also rule 2 of the two copy folders (docs/design/ownership.md): a topic in Code/sync/copy (what decides about a copy)
has a file of the same name in Code/hooks/Copy (what does it); an engine-only topic (perks) is fine. A folder in
Code/sync/copy is one topic, named by the folder.
Encoding's three rules (docs/design/encoding-layout.md): it includes no layer above it; every Values/ header is named,
directly or through another value, by a messages file; a messages file is includes, its own top-level types, one
Payloads block, then its message lines.
    scripts/check_layout.py            # the summary
    scripts/check_layout.py --list     # every offending include
"""
import collections
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODE = ROOT / "Code"
LAYERS = ("sync", "hooks", "engine", "plugin", "harness", "encoding")  # also where an include is looked up, as the build does
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def place(relative):
    parts = relative.split("/")
    if parts[0] != "sync":
        return parts[0]
    if len(parts) == 2:
        return "sync/core" if parts[1] == "SyncPch.h" else None
    # Code/sync/ports: the ports every feature shares, and the last ones that still name engine types.
    return "ports" if parts[1] == "ports" else f"sync/{parts[1]}"


def collect():
    files = {}
    for layer in LAYERS:
        for path in sorted((CODE / layer).rglob("*")):
            if path.suffix in (".h", ".cpp"):
                relative = path.relative_to(CODE).as_posix()
                files[relative] = place(relative)
    return files


def resolve(include, source, files):
    beside = (Path(source).parent / include).as_posix()
    # Code/ itself is an include root too (CommonLib's): <sync/core/World.h>.
    for candidate in [beside] + [f"{layer}/{include}" for layer in LAYERS] + [include]:
        if candidate in files:
            return candidate
    return None


def undone_decisions(code=CODE):
    """Rule 2: the Code/sync/copy topics with no file of the same name in Code/hooks/Copy (a decision nothing does).
    A topic is a file or a folder (Code/sync/copy/HandOver/: its files keep their own names, Host* ones too)."""
    def topics(folder):
        return {path.stem for path in folder.glob("*")
                if path.is_dir() or (path.suffix in (".h", ".cpp") and not path.stem.endswith("_tests"))}
    return sorted(topics(code / "sync" / "copy") - topics(code / "hooks" / "Copy"))


DECLARED = re.compile(r"^(?:struct|enum(?: class)?|using)\s+(\w+)", re.M)


def unreached_values(code=CODE):
    """Values/ headers no messages file names a type of, directly or through another value (a name, not an include)."""
    def words(path):
        return set(re.findall(r"\w+", COMMENTS.sub("", path.read_text(errors="ignore"))))
    values = {path: set(DECLARED.findall(path.read_text(errors="ignore"))) for path in (code / "encoding/Values").glob("*.h")}
    reached, frontier = set(), list((code / "encoding/Messages").glob("*.h"))
    while frontier:
        named = words(frontier.pop())
        for path, names in values.items():
            if path not in reached and names & named:
                reached.add(path)
                frontier.append(path)
    return sorted(path.relative_to(code).as_posix() for path in set(values) - reached)


MESSAGE_LINE = re.compile(r"struct \w+ final : MessageOf<[\w:]+, k\w+> \{\};$")


def misshapen_messages(code=CODE):
    """Lines in a messages file after its Payloads block that are neither a message line nor its comment."""
    found = []
    for path in sorted((code / "encoding/Messages").glob("*.h")):
        lines = path.read_text(errors="ignore").splitlines()
        start = next((i for i, line in enumerate(lines) if line.startswith("} // namespace Payloads")), len(lines))
        found += [(path.relative_to(code).as_posix(), i + 1) for i, line in enumerate(lines[start + 1:], start + 1)
                  if line.strip() and not line.startswith("//") and not MESSAGE_LINE.match(line)]
    return found


# Our hooks' words, which no engine file may use (comments and includes aside): the hook framework, sync's World
# (not an engine member or function file named World), the copy rows.
HOOK_WORDS = re.compile(r"\b(?:HOOK_ID|TrampolineOf|Hooks::|Initializer|World::|World(?=\s*[&*]\s*\w)|Copy::)")
COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/|^\s*#\s*include[^\n]*", re.S | re.M)


def engine_hook_words(files, code=CODE):
    """Engine files that name our hooks' words: with no include of ours, a forced header brought them in."""
    found = []
    for source in files:
        if source.startswith("engine/"):
            text = COMMENTS.sub("", (code / source).read_text(errors="ignore"))
            found += [(source, word) for word in sorted(set(HOOK_WORDS.findall(text)))]
    return found


def ambiguous_includes(files):
    """Headers two layers both answer to the same include string: <X/Y.h> in Code/sync and Code/hooks."""
    by_name = collections.defaultdict(list)
    for relative in files:
        layer, _, name = relative.partition("/")
        if relative.endswith(".h"):
            by_name[name].append(layer)
    return sorted((name, layers) for name, layers in by_name.items() if len(layers) > 1)


def main(argv):
    files = collect()
    edges = collections.defaultdict(list)  # (from, to) -> [(source, included)]
    for source, origin in files.items():
        if origin is None:
            continue
        text = (CODE / source).read_text(errors="ignore")
        for include in INCLUDE.findall(text):
            included = resolve(include, source, files)
            target = files.get(included) if included else None
            if target and target != origin:
                edges[(origin, target)].append((source, included))

    def count(test):
        return {pair: uses for pair, uses in edges.items() if test(*pair)}

    def is_feature(target):
        return target.startswith("sync/") and target not in ("sync/core", "sync/game")

    findings = [
        ("core uses a feature (must be 0)", count(lambda a, b: a == "sync/core" and (is_feature(b) or b == "sync/game"))),
        ("a feature uses game, the wiring (must be 0)", count(lambda a, b: is_feature(a) and b == "sync/game")),
        ("sync uses the engine or hooks (must be 0)", count(lambda a, b: a.startswith("sync/") and b in ("engine", "hooks"))),
        ("sync uses the plugin or the harness (must be 0)", count(lambda a, b: a.startswith("sync/") and b in ("plugin", "harness"))),
        ("the engine uses hooks, sync, the plugin or the harness (must be 0)",
         count(lambda a, b: a == "engine" and (b in ("hooks", "ports", "plugin", "harness") or b.startswith("sync/")))),
        ("hooks use the plugin or the harness (must be 0)", count(lambda a, b: a == "hooks" and b in ("plugin", "harness"))),
        ("encoding uses a layer above it (must be 0)", count(lambda a, b: a == "encoding")),
        ("two features use each other", {pair: uses for pair, uses in edges.items()
                                         if is_feature(pair[0]) and is_feature(pair[1]) and (pair[1], pair[0]) in edges}),
    ]
    unplaced = sorted(name for name, target in files.items() if target is None)
    listing = "--list" in argv
    total = 0
    for title, found in findings:
        includes = sum(len(uses) for uses in found.values())
        if "must be 0" in title:
            total += includes
        print(f"{includes:5}  {title}")
        for (origin, target), uses in sorted(found.items(), key=lambda item: -len(item[1])):
            print(f"         {len(uses):4}  {origin} -> {target}")
            if listing:
                for source, included in uses:
                    print(f"                 {source} includes {included}")
    print(f"{len(unplaced):5}  files in Code/sync outside a feature folder (must be 0)")
    for name in unplaced:
        print(f"         {name}")
    words = engine_hook_words(files, CODE)
    print(f"{len(words):5}  engine files that name our hooks' words (must be 0)")
    for source, word in words:
        print(f"         {source}: {word}")
    ambiguous = ambiguous_includes(files)
    print(f"{len(ambiguous):5}  include strings two layers answer (must be 0)")
    for name, layers in ambiguous:
        print(f"         {name}: {', '.join(layers)}")
    undone = undone_decisions(CODE)
    print(f"{len(undone):5}  Code/sync/copy topics with no file of their name in Code/hooks/Copy (must be 0)")
    for name in undone:
        print(f"         {name}")
    unreached = unreached_values(CODE)
    print(f"{len(unreached):5}  Values/ headers no messages file names (must be 0)")
    for name in unreached:
        print(f"         {name}")
    misshapen = misshapen_messages(CODE)
    print(f"{len(misshapen):5}  messages-file lines after the Payloads block that are not message lines (must be 0)")
    for name, line in misshapen:
        print(f"         {name}:{line}")
    sizes = collections.Counter(target for target in files.values() if target)
    print("\nfiles per place: " + ", ".join(f"{target} {n}" for target, n in sorted(sizes.items())))
    return 1 if "--strict" in argv and (total or unplaced or undone or words or ambiguous
                                          or unreached or misshapen) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
