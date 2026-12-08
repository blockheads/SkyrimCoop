#!/usr/bin/env python3
"""The C++ lint (docs/design/lint.md): clang-tidy (Code/.clang-tidy) and our AST rules (scripts/lint/ast_rules.txt)
over the files a change since origin/dev reaches (a changed .cpp, the includers of a changed header), or every file
with --all. Fails on any warning in our code; prints how many
NOLINT marks the code holds. Run by scripts/check.sh.
  scripts/lint.py            # the files the changes reach
  scripts/lint.py --all      # every file (minutes)
  scripts/lint.py FILE...    # these files
A file that came out clean is skipped until it, a header it includes, its command or the lint's rules change
(build/lint/clean.json)."""
import concurrent.futures
import hashlib
import json
import re
import shlex
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LLVM = ROOT / "build/toolchains/LLVM/bin"
BUILD_DATABASE = ROOT / "build/compile_commands.json"  # scripts/compile_commands.sh
DATABASE = ROOT / "build/lint/compile_commands.json"   # it, readable by the tools
RULES = ROOT / "scripts/lint/ast_rules.txt"
CLEAN = ROOT / "build/lint/clean.json"  # {file: the key it was clean at}
# One file a call (clang-query keeps every AST of its list); a call peaks near 0.9 GB (FakeEngine.cpp).
GB_A_JOB, MOST_JOBS = 1.2, 8
NOT_OURS = re.compile(r"(^|/)(Code/external|\.xmake|build/toolchains)/|^/usr/")
WARNING = re.compile(r"^(?P<path>[^\s:(]+)[:(](?P<line>\d+)[:,](?P<col>\d+)\)?:? (?:warning|error): (?P<text>.*)$")
# clang-cl's commands print path(line,col), clang's path:line:col.
BINDING = re.compile(r'^(?P<path>[^\s(:]+)(?:\((?P<line>\d+),\d+\)|:(?P<line2>\d+):\d+): note: "(?P<rule>\w+)" binds here')
RULE_TEXT = {
    "held_engine_pointer": "a reference-counted engine object held by raw pointer past the call (hold a handle, "
                           "an NiPointer or a form id)",
    "hand_scoped": "a thread-local set and put back by hand (ScopedSet)",
    "anonymous_reopened": "an anonymous namespace closed and opened again with nothing between that must be outside "
                          "(merge them)",
    "trampoline_apart": "a trampoline not directly above the definition that first calls it (its hook, or the helper "
                        "that calls it first), its comment above it",
}


def relative(path):
    path = Path(path)
    return path.relative_to(ROOT).as_posix() if path.is_absolute() and path.is_relative_to(ROOT) else path.as_posix()


def external(path):
    return "/.xmake/packages/" in path or path.startswith(("Code/external", str(ROOT / "Code/external")))


def lint_arguments(arguments):
    """The build's command for the tools: no PCH or outputs, warnings not errors, libraries' headers as system ones."""
    dropped = ("-Yu", "-Yc", "-Fd", "-Fo", "-Fp")
    kept = [a for a in arguments if not a.startswith(dropped) and a not in ("-WX", "-Werror", "-Zi", "-FS", "/Gy")]
    if "clang-cl" in kept[0]:
        kept[0] = str(LLVM / "clang-cl")
        kept[1:1] = ["/winsysroot", str(ROOT / "build/toolchains/winsysroot")]
        return [f"/external:I{a[2:]}" if a.startswith("-I") and external(a[2:]) else a for a in kept]
    kept[0] = str(LLVM / "clang++")
    return [f"-isystem{a[2:]}" if a.startswith("-I") and external(a[2:]) else a for a in kept
            if not a.startswith("-mfpu")]


def write_database():
    """build/lint/compile_commands.json from the build's, our files only."""
    if subprocess.run([str(ROOT / "scripts/compile_commands.sh")], cwd=ROOT, capture_output=True).returncode:
        return False
    entries = []
    for entry in json.loads(BUILD_DATABASE.read_text()):
        if NOT_OURS.search(relative(Path(entry["directory"]) / entry["file"])):
            continue
        arguments = entry.get("arguments") or shlex.split(entry["command"])
        entries.append({"directory": entry["directory"], "file": entry["file"], "arguments": lint_arguments(arguments)})
    DATABASE.parent.mkdir(parents=True, exist_ok=True)
    DATABASE.write_text(json.dumps(entries, indent=1))
    return True


def database_files():
    return {relative(Path(e["directory"]) / e["file"]) for e in json.loads(DATABASE.read_text())}


def changed_paths():
    """Every path changed since origin/dev (committed, staged, unstaged or new); None when git cannot say."""
    base = subprocess.run(["git", "merge-base", "HEAD", "origin/dev"], cwd=ROOT, capture_output=True, text=True)
    if base.returncode or not base.stdout.strip():
        return None
    diff = subprocess.run(["git", "diff", "--name-only", base.stdout.strip()], cwd=ROOT, capture_output=True,
                          text=True)
    new = subprocess.run(["git", "ls-files", "--others", "--exclude-standard"], cwd=ROOT, capture_output=True,
                         text=True)
    if diff.returncode or new.returncode:
        return None
    return set(diff.stdout.split()) | set(new.stdout.split())


def affected_files(known, changed, inputs):
    """The files a change reaches: a changed .cpp, and every .cpp that includes a changed header."""
    return sorted(file for file in known if changed & {relative(path) for path in inputs.reads(file)})


# A test's REQUIRE ends its case, which clang-tidy can't see: an optional read after it is checked.
TESTS = re.compile(r"(^Code/tests/|_tests\.cpp$|^Code/ui_workbench/)")
TEST_CHECKS = "-bugprone-unchecked-optional-access"


def tidy_command(path, fix=False):
    command = ["nice", str(LLVM / "clang-tidy"), "-p", str(DATABASE.parent), "--quiet"]
    if TESTS.search(path):
        command.append(f"--checks={TEST_CHECKS}")
    return command + (["--fix"] if fix else []) + [path]


def tidy(path):
    result = subprocess.run(tidy_command(path), cwd=ROOT, capture_output=True, text=True)
    found, seen = [], 0
    for line in result.stdout.splitlines():
        match = WARNING.match(line)
        if match:
            seen += 1
            # A compile error is the file's wherever it is: the rest of it was not checked.
            if not NOT_OURS.search(relative(match["path"])) or "clang-diagnostic-error" in match["text"]:
                found.append(f"{relative(match['path'])}:{match['line']}: {match['text']}")
        elif line.startswith(("error: ", "fatal error: ")):
            found.append(f"{path}: {line}")
    # Killed, crashed or failed with nothing to show: not clean.
    if result.returncode < 0 or (result.returncode and not seen and not found):
        found.append(f"{path}: clang-tidy failed (exit {result.returncode})")
    return found


def query(path):
    result = subprocess.run(["nice", str(LLVM / "clang-query"), "-p", str(DATABASE.parent), "-f", str(RULES), path],
                            cwd=ROOT, capture_output=True, text=True)
    found = []
    if result.returncode or "Error while processing" in result.stderr:
        found.append(f"{path}: clang-query could not parse it (exit {result.returncode})")
    for line in result.stdout.splitlines():
        match = BINDING.match(line)
        if match and match["rule"] in RULE_TEXT and not NOT_OURS.search(relative(match["path"])):
            line_number = match["line"] or match["line2"]
            found.append(f"{relative(match['path'])}:{line_number}: {RULE_TEXT[match['rule']]} [{match['rule']}]")
    return found


def blank_text(text):
    """The text with comments and literals blanked to spaces, every offset and newline kept."""
    out, i, n = [], 0, len(text)
    while i < n:
        if text.startswith("//", i):
            end = text.find("\n", i)
            end = n if end < 0 else end
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
        elif raw := re.match(r'R"([^(\s]*)\(', text[i:i + 20]):
            end = text.find(f'){raw[1]}"', i)
            end = n if end < 0 else end + len(raw[1]) + 2
        elif text[i] == '"' or (text[i] == "'" and not (i and text[i - 1].isdigit())):  # not 1'000
            end = i + 1
            while end < n and text[end] not in (text[i], "\n"):
                end += 2 if text[end] == "\\" else 1
            end += 1
        else:
            out.append(text[i])
            i += 1
            continue
        out.append(re.sub(r"[^\n]", " ", text[i:end]))
        i = end
    return "".join(out)


OPENS_NAMESPACE = re.compile(r"(^|\W)namespace(\s+[\w:]+)?\s*$")
TRAMPOLINE = re.compile(r"\bHooks::TrampolineOf<[^;{}]*?>\s+(\w+)\s*;")


def braces(text):
    """Each brace pair: (open, close, enclosing pairs, whether a namespace opens it, whether it is anonymous)."""
    pairs, stack = [], []
    for match in re.finditer(r"[{}]", text):
        if match[0] == "{":
            named = OPENS_NAMESPACE.search(text[max(0, match.start() - 200):match.start()])
            stack.append((match.start(), bool(named), bool(named and not named[2])))
        elif stack:
            start, namespace, anonymous = stack.pop()
            pairs.append((start, match.start(), len(stack), namespace, anonymous))
    return sorted(pairs)


def line_of(text, offset):
    return text.count("\n", 0, offset) + 1


def anonymous_reopened(text):
    """Lines where an anonymous namespace closes and another opens at its level with only comments, blank and
    preprocessor lines between."""
    found, pairs = [], [p for p in braces(text) if p[4]]
    for (_, close, level, _, _), (start, _, next_level, _, _) in zip(pairs, pairs[1:]):
        between = text[close + 1:text.rfind("namespace", 0, start)]
        if level == next_level and not any(line.strip() and not line.lstrip().startswith("#")
                                           for line in between.split("\n")):
            found.append(line_of(text, close))
    return found


def next_declaration(text, start):
    """The declaration from start: (what comes before its body, its body or None)."""
    nesting = 0
    for i in range(start, len(text)):
        if text[i] in "([":
            nesting += 1
        elif text[i] in ")]":
            nesting -= 1
        elif nesting == 0 and text[i] == ";":
            return text[start:i], None
        elif nesting == 0 and text[i] == "{":
            depth = 0
            for end in range(i, len(text)):
                depth += {"{": 1, "}": -1}.get(text[end], 0)
                if depth == 0:
                    return text[start:i], text[i:end + 1]
    return text[start:], None


def trampolines_apart(text, raw):
    """Lines of namespace-scope trampolines not followed, past blank lines, namespace braces and other trampolines, by
    a definition (a function, or a type's) that calls them, or by the declaration of a function whose definition does
    (a file that lists its hooks first). The hook's comment goes above the trampoline."""
    found, pairs = [], braces(text)
    skipped = re.compile(rf"(\s|\}}(?=\s*\n)|namespace\s*\{{|{TRAMPOLINE.pattern})*")
    for match in TRAMPOLINE.finditer(text):
        if not all(namespace for start, close, _, namespace, _ in pairs if start < match.start() < close):
            continue  # a member or a local
        after = skipped.match(text, match.end()).end()
        head, body = next_declaration(text, after)
        if body is None and (name := re.search(r"(\w+)\s*\($", head.split("(")[0] + "(")):
            body = next((defined for call in re.finditer(rf"\b{name[1]}\s*\(", text[after + len(head):])
                         if (defined := next_declaration(text, after + len(head) + call.start())[1])), None)
        definition = "(" in head and "=" not in head.split("(")[0] or re.match(r"\s*(struct|class)\b", head)
        commented = any(line.lstrip().startswith(("//", "/*")) for line in raw[match.end():after].split("\n")[1:])
        if commented or not (body and definition and re.search(rf"\b{match[1]}\b", body)):
            found.append(line_of(text, match.start()))
    return found


def layout(path):
    """The text rules: anonymous namespaces merged, and in the engine each trampoline above its caller."""
    try:
        raw = (ROOT / path).read_text(errors="replace")
    except OSError:
        return [f"{path}: could not be read"]
    text = blank_text(raw)
    hits = [(line, "anonymous_reopened") for line in anonymous_reopened(text)]
    if path.startswith("Code/engine/"):
        hits += [(line, "trampoline_apart") for line in trampolines_apart(text, raw)]
    return [f"{path}:{line}: {RULE_TEXT[rule]} [{rule}]" for line, rule in hits]


def nolint_count():
    out = subprocess.run(["git", "grep", "-c", "NOLINT", "--", "Code", ":!Code/external"], cwd=ROOT,
                         capture_output=True, text=True).stdout
    return sum(int(line.rsplit(":", 1)[1]) for line in out.splitlines())


def jobs():
    """As many as the free memory holds, up to MOST_JOBS."""
    try:
        meminfo = Path("/proc/meminfo").read_text()
        free_gb = int(re.search(r"MemAvailable:\s+(\d+)", meminfo)[1]) / 2**20
    except (OSError, TypeError):
        return 2
    return max(1, min(MOST_JOBS, int(free_gb / GB_A_JOB)))


INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


class Inputs:
    """What a file's lint depends on: its command, its text and our headers it includes (every #include, whatever
    the #if around it: a superset is safe), and the lint's own rules."""

    def __init__(self, database):
        self.commands = {}  # a file built twice (two targets) is checked under both commands' inputs
        for entry in database:
            self.commands.setdefault(relative(Path(entry["directory"]) / entry["file"]), []).extend(entry["arguments"])
        self.texts, self.found = {}, {}
        rules = sorted((ROOT / "Code").rglob(".clang-tidy")) + [RULES, Path(__file__)]
        tools = str((LLVM / "clang-tidy").stat().st_mtime_ns).encode()  # a new LLVM checks more
        self.rules = hashlib.sha256(tools + b"".join(path.read_bytes() for path in rules)).digest()

    def text(self, path):
        if path not in self.texts:
            try:
                self.texts[path] = path.read_bytes()
            except OSError:
                self.texts[path] = b""
        return self.texts[path]

    def directories(self, arguments):
        """Our include directories in a command (not the libraries' system ones)."""
        found, take = [], False
        for argument in arguments:
            if take:
                found.append(argument)
                take = False
            elif argument in ("-I", "/I"):
                take = True
            elif argument.startswith(("-I", "/I")) and not argument.startswith("/imsvc"):
                found.append(argument[2:])
        # Not resolved: build is a link out of the checkout, and build/BuildInfo.h is ours.
        return tuple(ROOT / d for d in found if not external(d) and (ROOT / d).is_relative_to(ROOT))

    def forced(self, arguments):
        """The headers a command includes before the file: clang-cl's -FI, clang's -include."""
        names = [a[3:] for a in arguments if a.startswith(("-FI", "/FI"))]
        return names + [after for flag, after in zip(arguments, arguments[1:]) if flag == "-include"]

    def resolve(self, name, beside, directories):
        key = (name, beside, directories)
        if key not in self.found:
            self.found[key] = next((candidate for candidate in (beside / name, *(d / name for d in directories))
                                    if candidate.is_file()), None)
        return self.found[key]

    def reads(self, file):
        """The file and every header of ours it includes, through other headers too."""
        arguments = self.commands.get(file, [])
        directories = self.directories(arguments)
        seen, pending = set(), [ROOT / file] + [found for name in self.forced(arguments)
                                                if (found := self.resolve(name, ROOT, directories))]
        while pending:
            path = pending.pop()
            if path in seen:
                continue
            seen.add(path)
            for name in INCLUDE.findall(self.text(path).decode(errors="replace")):
                if found := self.resolve(name, path.parent, directories):
                    pending.append(found)
        return seen

    def key(self, file):
        digest = hashlib.sha256(self.rules + json.dumps(self.commands.get(file, [])).encode())
        for path in sorted(self.reads(file)):
            digest.update(str(path).encode() + self.text(path))
        return digest.hexdigest()


def lint(file):
    return layout(file) + tidy(file) + query(file)


def run(files, inputs):
    """Every file's problems; the clean ones are remembered and skipped next time while their inputs hold."""
    clean = json.loads(CLEAN.read_text()) if CLEAN.exists() else {}
    keys = {file: inputs.key(file) for file in files}
    todo = [file for file in files if clean.get(file) != keys[file]]
    with concurrent.futures.ThreadPoolExecutor(jobs()) as pool:
        results = dict(zip(todo, pool.map(lint, todo)))
    for file, hits in results.items():
        if hits:
            clean.pop(file, None)
        else:
            clean[file] = keys[file]
    CLEAN.write_text(json.dumps(clean, indent=1, sort_keys=True))
    return len(todo), sorted({hit for hits in results.values() for hit in hits})


def main(arguments):
    if not write_database():
        print("lint: scripts/compile_commands.sh failed: configure both builds first")
        return 1
    known = sorted(name for name in database_files() if not NOT_OURS.search(name))
    inputs = Inputs(json.loads(DATABASE.read_text()))
    if arguments == ["--all"]:
        files = known
    elif arguments:
        files = [relative(Path(name).resolve()) for name in arguments]
    else:
        changed = changed_paths()
        if changed is None:
            print("lint: git cannot name the changes since origin/dev (fetch it): scripts/lint.py --all lints all")
            return 1
        files = affected_files(known, changed, inputs)
    linted, hits = run(files, inputs)
    for hit in hits:
        print(hit)
    print(f"lint: {len(files)} files ({len(files) - linted} unchanged since clean), {len(hits)} problems; "
          f"{nolint_count()} NOLINT marks in the code")
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
