"""Check the cases actually linked into the rewrite's Catch2 v2 GameTests binary."""
import ast
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Case:
    name: str
    where: str
    tags: frozenset[str]
    scenario: bool

    @property
    def hidden(self):
        return any(t.startswith(".") or t in {"hide", "!hide"} for t in self.tags)


STRING = r'"(?:[^"\\\n]|\\.)*"'
DECL = re.compile(r"^[ \t]*(SCENARIO|TEST_CASE)(_METHOD)?\s*\(", re.M)
ARGS = re.compile(rf"\s*((?:{STRING}\s*)+)(?:,\s*((?:{STRING}\s*)+))?\)")


def declarations(file, text):
    # Keep string literals and line numbers when removing comments.
    text = re.sub(rf"({STRING})|//[^\n]*|/\*.*?\*/",
                  lambda m: m[1] or " " + "\n" * m[0].count("\n"), text, flags=re.S)
    if DECL.search(text) and re.search(r"^\s*#\s*if", text, re.M):
        raise ValueError(f"{file} conditional compilation needs review")
    for start in DECL.finditer(text):
        line = text.count("\n", 0, start.start()) + 1
        where = f"{file}:{line}"
        pos = text.find(",", start.end()) + 1 if start[2] else start.end()
        args = ARGS.match(text, pos)
        if not args:
            raise ValueError(f"{where} unsupported Catch declaration")
        name, tags = ("".join(map(ast.literal_eval, re.findall(STRING, arg or ""))) for arg in args.groups())
        yield Case(name, where, frozenset(re.findall(r"\[([^]]+)\]", tags)), start[1] == "SCENARIO")


def game_sources(folder):
    return {p.relative_to(folder).as_posix(): p.read_text(encoding="utf-8") for p in sorted(folder.rglob("*.cpp"))}


def check_titles(files, names):
    # Compare the actual Catch2 registration with all visible declarations, even outside Xmake's file list.
    titles = {}
    for path, source in files.items():
        for case in declarations(path, source):
            if case.hidden:
                continue
            title = "Scenario: " + case.name if case.scenario else case.name
            if title in titles:
                raise SystemExit(f"Duplicate Catch2 title at {titles[title]} and {case.where}: {title}")
            titles[title] = case.where
    missing = sorted(titles.keys() - names)
    if missing:
        raise SystemExit("Game cases absent from the binary\n" + "\n".join(f"{titles[n]}  {n}" for n in missing))
    stale = sorted(names - titles.keys())
    if stale:
        raise SystemExit("Game cases absent from the source\n" + "\n".join(stale))


def listing(binary, option, *filters):
    # Catch2 v2 returns the number listed (the low byte on Unix).
    result = subprocess.run([binary, option, *filters], encoding="utf-8", stdout=subprocess.PIPE)
    lines = result.stdout.splitlines()
    if option == "--list-tags":
        lines = [tag for line in lines for tag in re.findall(r"\[([^]]+)\]", line)]
    if result.returncode not in (len(lines), len(lines) % 256):
        raise SystemExit(f"Could not list {option} (exit {result.returncode})")
    return lines


def check_rule_links(known, tags):
    stale = sorted(set(tags) - known)
    if stale:
        raise SystemExit("Unknown requirement tags\n" + "\n".join(stale))
    # Every rule needs a game case. Some engine facts can only be observed in Skyrim.
    missing = sorted(tag for tag in known.difference(tags) if ":R" in tag)
    if missing:
        raise SystemExit("Requirements without a linked GameTest\n" + "\n".join(missing))


def check(binary):
    root = Path(__file__).resolve().parents[1]
    docs = root / "docs" / "requirements"
    known = {f"req:{file.relative_to(docs).with_suffix('').as_posix()}:{number}"
             for file in docs.rglob("*.md")
             for number in re.findall(r"\*\*([RE]\d+)\.", file.read_text(encoding="utf-8"))}
    tags = [tag for tag in listing(binary, "--list-tags") if tag.startswith("req:")]
    if not tags:
        raise SystemExit("No requirement tags in GameTests")
    check_rule_links(known, tags)

    # Let Catch apply its own filters. A test can exercise several rules.
    names = set(listing(binary, "--list-test-names-only"))
    check_titles(game_sources(root / "Code/tests/games"), names)
    linked = set(listing(binary, "--list-test-names-only", ",".join(f"[{tag}]" for tag in tags)))
    internal = set(listing(binary, "--list-test-names-only", "[infrastructure]"))
    missing = names - linked - internal
    print(f"GameTests {len(linked)}/{len(names)} linked to {len(tags)} requirements or engine facts, "
          f"{len(internal - linked)} infrastructure cases")
    if missing:
        raise SystemExit("Missing requirement tags\n" + "\n".join(sorted(missing)))


if __name__ == "__main__":
    check(sys.argv[1])
