"""Compare GameTests source declarations with the pre-rewrite suite.

Retire this migration report with the final legacy flow source.
Run python3 scripts/rewrite_coverage.py from the repo root. Use --cases to
find a legacy title, --active for possible replacements, --holes for gaps,
--requirements for evidence locations and inherited bullets. Maintain reviewed
links in rewrite_coverage.tsv. No test execution or pass claims here. Run
check_game_requirements.py separately against the actual linked binary.
Skipped titles are still declared outside the active list or hidden. Missing
titles have neither a declaration nor a reviewed disposition.
"""
import argparse
import ast
import io
import posixpath
import re
import shutil
import subprocess
import tarfile
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAMES = Path("Code/tests/games")
BASE = "dc4d621a2"
MAP = Path(__file__).with_suffix(".tsv")
STATES = ("same-name", "replaced", "changed", "retired", "engine-only", "skipped", "missing")


@dataclass(frozen=True)
class Case:
    name: str
    where: str
    tags: frozenset[str]

    @property
    def hidden(self):
        return any(t.startswith(".") or t in {"hide", "!hide"} for t in self.tags)


def baseline(gate=False):
    # Keep the current-case checks usable in source archives and shallow checkouts.
    if gate and (not shutil.which("git") or subprocess.run(
            ["git", "cat-file", "-e", f"{BASE}^{{commit}}"], cwd=ROOT, stderr=subprocess.DEVNULL).returncode):
        print(f"No {BASE} available. Checking active cases and ledger destinations only.")
        return {}
    # Read the original *.cpp glob even after files have been deleted or reused.
    data = subprocess.check_output(["git", "archive", BASE, "--", GAMES.as_posix()], cwd=ROOT)
    with tarfile.open(fileobj=io.BytesIO(data)) as archive:
        return {Path(f.name).name: archive.extractfile(f).read().decode()
                for f in archive if f.isfile() and Path(f.name).parent == GAMES and f.name.endswith(".cpp")}


def selected(lua, files):
    # Only the literal GameTests file list. Never silently count every parked flow.
    lua = re.sub(r"--.*", "", lua)
    body = re.search(r'''target\(["']GameTests["']\)(.*?)target_end\(\)''', lua, re.S)
    if not body or re.search(r"\b(remove_files|if|for|includes)\b", body[1]):
        raise ValueError("Expected unconditional GameTests add_files in xmake.lua")
    result = set()
    for args in re.findall(r"\badd_files\s*\((.*?)\)", body[1], re.S):
        for arg in args.split(","):
            if not arg.strip():
                continue
            match = re.fullmatch(r'''\s*["']([^"']+)["']\s*''', arg)
            if not match:
                raise ValueError(f"Expected literal GameTests source, got {arg}")
            name = match[1]
            if name.startswith("../"):
                continue
            if name == "*.cpp":
                result.update(files)
            elif name in files:
                result.add(name)
            else:
                raise ValueError(f"Missing or unsupported GameTests source {name}")
    if not result:
        raise ValueError("Empty GameTests source list")
    return result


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
        yield Case(name, where, frozenset(re.findall(r"\[([^]]+)\]", tags)))


def index(cases):
    result = {}
    for case in cases:
        if case.name in result:
            raise ValueError(f"Ambiguous title at {case.where} and {result[case.name].where}: {case.name}")
        result[case.name] = case
    return result


def inventory(old, files, built):
    live, parked, retained = [], {}, set()
    for file, text in files.items():
        for case in declarations(file, text):
            if case.name in old and old[case.name].where.startswith(file + ":"):
                retained.add(case.name)
            if file in built and not case.hidden:
                live.append(case)
            else:
                parked[case.name] = case
    return index(live), parked, old.keys() - retained


def cited_rules(key, item):
    """Collect numbered references such as [dialogue](dialogue.md) R1 to R5."""
    rules = set()
    for path, numbers in re.findall(r"\]\(([^)#]+)\.md(?:#[^)]*)?\)\s+(R\d+(?:(?:, | and | to )R\d+)*)", item):
        doc = posixpath.normpath(posixpath.join(posixpath.dirname(key), path))
        for start, end in re.findall(r"R(\d+)(?: to R(\d+))?", numbers):
            rules.update(f"{doc}:R{i}" for i in range(int(start), int(end or start) + 1))
    return rules


def documents(texts):
    ids, bullets, filters = set(), {}, set()
    for key, text in texts.items():
        # Same ID convention as check_game_requirements.py.
        ids.update(f"{key}:{n}" for n in re.findall(r"\*\*([RE]\d+)\.", text))
        inherited = text.partition("## From the general rules")[2].partition("\n## ")[0]
        for item in re.split(r"^- ", inherited, flags=re.M)[1:]:
            heading = re.match(r"\*\*(.*?)\*\*", item, re.S)
            if not heading:
                raise ValueError(f"{key} expected bold inherited heading: {item[:50]}")
            name = key + "#" + " ".join(heading[1].split())
            bullets[name] = cited_rules(key, " ".join(item.split()))
        # A bare filter continues the last named suite, even after explanatory prose.
        suite = None
        heading = re.search(r"^(?:Checked by:|## Checked by$)", text, re.M)
        if not heading:
            continue
        checked = text[heading.end():].partition("## Engine facts")[0]
        for prefix, spec in re.findall(r'`(?:(\w+Tests)\s+)?"(\[[^"]+)"`', checked):
            suite = prefix or suite
            if suite == "GameTests":
                if not re.fullmatch(r"(\[[^]]+\])+", spec):
                    raise ValueError(f"{key} unsupported filter {spec}")
                filters.add((key, spec))
    return ids, bullets, filters


def reviewed(lines, old, active, ids, bullets):
    links = {}
    for number, line in enumerate(lines, 1):
        if not line.strip() or line.startswith("#"):
            continue
        fields = line.split("\t")
        if len(fields) != 5:
            raise ValueError(f"{MAP.name}:{number} expected five tab-separated fields")
        kind, rule, source, target, note = fields
        if kind == "inherited":
            if source not in bullets:
                raise ValueError(f"{MAP.name}:{number} unknown inherited bullet {source}")
            cited = bullets[source]
            if cited and rule not in cited:
                raise ValueError(f"{MAP.name}:{number} {source} cites {sorted(cited)}, got {rule}")
            valid = bool(cited) or rule.startswith(("general/", "party/"))
        else:
            valid = (old is None or source in old) and kind in {"replaced", "changed", "retired", "engine-only"}
        if kind in {"retired", "engine-only"}:
            valid = valid and source not in active and target == "-" and (rule in ids or rule == "-")
        else:
            valid = valid and target in active and rule in ids and f"req:{rule}" in active[target].tags
            valid = valid and (source not in active or (kind == "changed" and source == target))
        if not valid or source in links or not note.strip():
            raise ValueError(f"{MAP.name}:{number} invalid, stale or duplicate mapping for {source}")
        destination = f"{active[target].where}  {target}" if target in active else "-"
        links[source] = kind, f"{rule} -> {destination}  {note}"
    return links


def classify(name, active, parked, links):
    if name in links:
        return links[name]
    if name in active:
        return "same-name", active[name].where
    if name in parked:
        return "skipped", parked[name].where
    return "missing", ""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cases", nargs="?", choices=("all", *STATES), const="all")
    parser.add_argument("--active", action="store_true", help="list active titles with tags")
    parser.add_argument("--files", action="store_true", help="show legacy titles displaced from each source file")
    parser.add_argument("--requirements", action="store_true")
    parser.add_argument("--holes", action="store_true")
    parser.add_argument("--checked", action="store_true", help="list all documented GameTests tag filters")
    parser.add_argument("--gate", action="store_true", help="check current links even without git history")
    args = parser.parse_args()

    original = baseline(args.gate)
    old = index(c for f, text in original.items() for c in declarations(f, text))
    folder = ROOT / GAMES
    files = {p.name: p.read_text(encoding="utf-8") for p in sorted(folder.glob("*.cpp"))}
    built = selected((folder / "xmake.lua").read_text(encoding="utf-8"), files)
    active, parked, displaced = inventory(old, files, built)
    docs = ROOT / "docs/requirements"
    ids, bullets, filters = documents({p.relative_to(docs).with_suffix("").as_posix(): p.read_text(encoding="utf-8")
                                       for p in docs.rglob("*.md")})
    rows = MAP.read_text(encoding="utf-8").splitlines()
    links = reviewed(rows, old if original else None, active, ids, bullets)
    evidence = {rule: [] for rule in ids}
    for case in active.values():
        rules = {tag[4:] for tag in case.tags if tag.startswith("req:")}
        if rules - ids or (not rules and "infrastructure" not in case.tags):
            raise ValueError(f"{case.where} unknown or missing requirement tags {sorted(rules - ids)}")
        for rule in rules:
            evidence[rule].append(case.where)

    linked = {loc for locations in evidence.values() for loc in locations}
    if not linked:
        raise ValueError("No active requirement tags")
    print(f"GameTests source only (no run): {len(active)} active in {len(built)} files, "
          f"{len(linked)} tagged, {len(active) - len(linked)} infrastructure only")
    if args.active:
        for case in active.values():
            print(f"  {case.where}  {case.name}  " + "".join(f"[{tag}]" for tag in sorted(case.tags)))
    groups = {state: [] for state in STATES}
    if original:
        print(f"{BASE}: {len(old)} legacy declarations (same-name does not verify assertions)")
        for case in old.values():
            state, detail = classify(case.name, active, parked, links)
            groups[state].append((case, detail))
        for state, rows in groups.items():
            print(f"{state:12} {len(rows):4}")
            if args.cases in ("all", state):
                for case, detail in rows:
                    print(f"  {case.where}  {case.name}  {detail}".rstrip())
        print(f"Legacy titles absent from original file (any status): {len(displaced)}")
        if args.files or displaced:
            open_titles = {c.name for kind in ("skipped", "missing") for c, _ in groups[kind]}
            for file in sorted(original):
                titles = {c.name for c in old.values() if c.where.startswith(file + ":")}
                lost = titles & displaced
                if lost or (args.files and titles):
                    print(f"  {file}  {len(titles & open_titles)}/{len(titles)} skipped or missing, "
                          f"{len(lost)} displaced" + (" (deleted)" if file not in files else ""))

    for letter, label in (("R", "requirements"), ("E", "engine facts")):
        keys = sorted(k for k in ids if f":{letter}" in k)
        print(f"{label} tagged: {sum(bool(evidence[k]) for k in keys)}/{len(keys)}")
        for key in keys:
            if args.requirements or (args.holes and not evidence[key]):
                print(f"  {key}  {', '.join(evidence[key]) or 'untagged'}")
    print(f"Inherited bullets mapped: {len(bullets.keys() & links.keys())}/{len(bullets)}")
    for key in sorted(bullets):
        if args.requirements or (args.holes and key not in links):
            print(f"  {key}  {links[key][1] if key in links else 'unmapped'}")
    counts = {}
    for doc, spec in filters:
        required = set(re.findall(r"\[([^]]+)\]", spec))
        counts[doc, spec] = sum(required <= c.tags for c in active.values())
    print(f"Documented GameTests filters matching active cases: {sum(map(bool, counts.values()))}/{len(counts)}")
    for (doc, spec), count in sorted(counts.items()):
        if args.checked or (args.holes and not count):
            print(f"  {doc} {spec}  {count}")
    if bullets.keys() - links.keys() or not all(counts.values()) or groups["missing"] or groups["skipped"]:
        raise ValueError("Incomplete rewrite coverage. Check --holes, --cases missing and --cases skipped.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        raise SystemExit(str(exc)) from exc
