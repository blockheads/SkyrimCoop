#!/usr/bin/env python3
"""The C++ lint (docs/design/lint.md): clang-tidy (Code/.clang-tidy) and our AST rules (scripts/lint/ast_rules.txt)
over the files a change since origin/dev reaches (a changed .cpp, the includers of a changed header), or every file
with --all. Fails on any warning in our code; prints how many
NOLINT marks the code holds. Run by scripts/check.sh.
  scripts/lint.py            # the files the changes reach
  scripts/lint.py --all      # every file (minutes)
  scripts/lint.py --rewrite  # handler targets in the configured native build
  scripts/lint.py --rewrite-plugin  # active SKSE plugin, adapters, hooks, harness and loader
  scripts/lint.py FILE...    # these files
  scripts/lint.py --fix [FILE...]  # merge the anonymous namespaces it safely can (every .cpp by default); never in the gate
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
    "loose_trampoline": "a hook by trampoline variable: a hook struct (Hooks/Detour.h, Hooks::Install) instead",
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


def rewrite_unit(arguments, plugin=False):
    """Use the native targets' actual object paths so unported sources stay out of the partial gate."""
    if plugin:
        return any(re.search(r"\.objs/(SkyrimCoopObjects|SkyrimCoopPlugin|SkyrimCoopLoader)/", arg.replace("\\", "/"))
                   for arg in arguments)
    return any(re.search(r"\.objs/(Network|SkyrimCoopRules|SkyrimCoopSync|SkyrimSaveTransfer|SkyrimEncoding|UnitTests|HostAuthorityTests|"
                         r"GameTests|TPTests)/", arg.replace("\\", "/")) for arg in arguments)


def write_database(rewrite=False, plugin=False):
    """build/lint/compile_commands.json from the build's, our files only."""
    source = BUILD_DATABASE
    command = [str(ROOT / "scripts/compile_commands.sh")]
    if rewrite:
        source = DATABASE.parent / ("plugin" if plugin else "native") / "compile_commands.json"
        wrapper = "xmake-msvc.sh" if plugin or sys.platform == "win32" else "xmake-linux.sh"
        command = [str(ROOT / "scripts" / wrapper), "project", "-k", "compile_commands", str(source.parent)]
    if subprocess.run(command, cwd=ROOT, capture_output=True).returncode:
        return False
    entries = []
    for entry in json.loads(source.read_text()):
        if NOT_OURS.search(relative(Path(entry["directory"]) / entry["file"])):
            continue
        arguments = entry.get("arguments") or shlex.split(entry["command"])
        if rewrite and not rewrite_unit(arguments, plugin):
            continue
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


# Rule 3 (docs/design/ownership.md, "Two copy folders"): Code/hooks/Copy/ decides nothing. Its .clang-tidy caps a
# function's cognitive complexity; the functions over the cap today are listed here and may only leave (their decision
# to Code/sync/copy/, as KeepCopyPackage's went to copy/AiState.h). A hook is named by its struct.
COMPLEXITY = "readability-function-cognitive-complexity"
COPY_DOES = "Code/hooks/Copy/"
COPY_DECIDES = {
    "Code/hooks/Copy/AiState.cpp": {"InitFromPackage::Hook"},
    "Code/hooks/Copy/CombatGroups.cpp": {"MatchTargets", "HeldByOwners", "PlayerFoes", "Hold"},
    "Code/hooks/Copy/Equipment.cpp": {"UnEquip::Hook"},
    "Code/hooks/Copy/Magic.cpp": {"HasMagicEffectWithKeyword::Hook"},
    "Code/hooks/Copy/Movement.cpp": {"UpdateCopyAI"},
}
COMPLEX_FUNCTION = re.compile(r"(?:function '(?P<name>[^']+)'|lambda) has cognitive complexity")
STRUCT = re.compile(r"^\s*struct (\w+)")


def copy_function(path, line, text):
    """The name COPY_DECIDES lists a finding by: Struct::Hook for a hook, else the function's own (lambda: its line)."""
    match = COMPLEX_FUNCTION.search(text)
    name = match["name"] if match and match["name"] else f"lambda:{line}"
    if name != "Hook":
        return name
    try:
        lines = (ROOT / path).read_text(errors="replace").splitlines()[:line]
    except OSError:
        return name
    structs = [found[1] for found in map(STRUCT.match, lines) if found]
    return f"{structs[-1]}::Hook" if structs else name


def copy_decisions(main, hits):
    """Rule 3's findings among hits [(path, line, text)]: a listed function is let through, one listed that is under
    the cap now is a finding (take it off), any other over it is one; the cap's findings in headers outside Copy/ drop."""
    found, named = [], set()
    for path, line, text in hits:
        if not path.startswith(COPY_DOES):
            continue
        name = copy_function(path, line, text)
        named.add(name)
        if name not in COPY_DECIDES.get(path, ()):
            found.append(f"{path}:{line}: {text} (Code/hooks/Copy/ decides nothing: its decision to Code/sync/copy/)")
    for name in sorted(COPY_DECIDES.get(main, set()) - named):
        found.append(f"{main}: {name} is under the cap now: take it off COPY_DECIDES in scripts/lint.py")
    return found


def tidy(path):
    result = subprocess.run(tidy_command(path), cwd=ROOT, capture_output=True, text=True)
    found, seen, complex_hits = [], 0, []
    for line in result.stdout.splitlines():
        match = WARNING.match(line)
        if match:
            seen += 1
            if COMPLEXITY in match["text"]:
                complex_hits.append((relative(match["path"]), int(match["line"]), match["text"]))
            # A compile error is the file's wherever it is: the rest of it was not checked.
            elif not NOT_OURS.search(relative(match["path"])) or "clang-diagnostic-error" in match["text"]:
                found.append(f"{relative(match['path'])}:{match['line']}: {match['text']}")
        elif line.startswith(("error: ", "fatal error: ")):
            found.append(f"{path}: {line}")
    if path.startswith(COPY_DOES):
        found += copy_decisions(path, complex_hits)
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


# A hook is a struct (Hooks/Detour.h); a trampoline variable is left only where the struct form has none: a hook chained
# under another (Hooks::Chain) or one the harness puts in while the game runs (Hooks::HookNow).
LOOSE_TRAMPOLINE = re.compile(r"\bHooks::TrampolineOf<|\bHOOK_ID(?:_IMMEDIATE)?\(")
TRAMPOLINE_LEFTOVERS = {
    "Code/hooks/Hooks/FunctionHook.h", "Code/hooks/Hooks/Detour.h",
    "Code/hooks/Bridges/CrimeBridge.cpp",  # Chain under PartyAggro's 37534 and 37667
    "Code/harness/TestHarness/ActivateWatch.cpp", "Code/harness/TestHarness/AnimationTrace.cpp",
    "Code/harness/TestHarness/ClipLoads.cpp", "Code/harness/TestHarness/GraphStreamCheck.cpp",
    "Code/harness/TestHarness/SwingWatch.cpp",  # HookNow or Chain, on a harness command
}


def loose_trampolines(path, text):
    if path in TRAMPOLINE_LEFTOVERS:
        return []
    return [line_of(text, match.start()) for match in LOOSE_TRAMPOLINE.finditer(text)]


def layout(path):
    """The text rules: anonymous namespaces merged, hooks as structs."""
    try:
        text = blank_text((ROOT / path).read_text(errors="replace"))
    except OSError:
        return [f"{path}: could not be read"]
    return [f"{path}:{line}: {RULE_TEXT['anonymous_reopened']} [anonymous_reopened]" for line in anonymous_reopened(text)] + \
        [f"{path}:{line}: {RULE_TEXT['loose_trampoline']} [loose_trampoline]" for line in loose_trampolines(path, text)]


# --fix: the layout rule's rewrite, only where the right text is unambiguous; anything else stays a finding.
CLOSE_LINE = re.compile(r"\}\s*(//.*)?")


def fix_anonymous(raw):
    """Merges each anonymous namespace opened again past comments and blank lines: the comments go inside."""
    refused = set()
    while True:
        text, lines = blank_text(raw), raw.split("\n")
        pairs = [p for p in braces(text) if p[4]]
        for (_, close, level, _, _), (start, _, next_level, _, _) in zip(pairs, pairs[1:]):
            keyword = text.rfind("namespace", 0, start)
            close_line, open_line, brace_line = (line_of(text, at) - 1 for at in (close, keyword, start))
            between = lines[close_line + 1:open_line]
            if level != next_level or close in refused or any(line.strip() and not line.lstrip().startswith("//")
                                                              for line in between):
                continue
            one_line = open_line == brace_line and re.fullmatch(r"namespace\s*\{", lines[open_line].strip())
            two_lines = (brace_line == open_line + 1 and lines[open_line].strip() == "namespace"
                         and lines[brace_line].strip() == "{")
            if not CLOSE_LINE.fullmatch(lines[close_line].strip()) or not (one_line or two_lines):
                refused.add(close)
                continue
            before = lines[close_line - 1] if close_line else ""
            kept = [line for i, line in enumerate(between)
                    if line.strip() or (between[i - 1].strip() if i else before.strip())]  # no double blank
            raw = "\n".join(lines[:close_line] + kept + lines[brace_line + 1:])
            break
        else:
            return raw


def fix_layout(path):
    """The file with the layout rule's fixes; the same text when there is nothing it can fix."""
    return fix_anonymous((ROOT / path).read_text())


def fix_main(files):
    """--fix: rewrites the files (every .cpp of ours by default), then prints what is left."""
    files = files or [name for name in subprocess.run(["git", "ls-files", "Code/*.cpp"], cwd=ROOT, capture_output=True,
                                                      text=True).stdout.split() if not NOT_OURS.search(name)]
    changed = 0
    for path in files:
        fixed = fix_layout(path)
        if fixed != (ROOT / path).read_text():
            (ROOT / path).write_text(fixed)
            changed += 1
    left = [hit for path in files for hit in layout(path)]
    for hit in left:
        print(hit)
    print(f"lint --fix: {changed} of {len(files)} files rewritten, {len(left)} layout problems left (not fixed safely)")
    return 1 if left else 0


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
    if arguments[:1] == ["--fix"]:
        return fix_main([relative(Path(name).resolve()) for name in arguments[1:]])
    plugin = arguments == ["--rewrite-plugin"]
    rewrite = plugin or arguments == ["--rewrite"]
    if not write_database(rewrite, plugin):
        print("lint: failed to generate compilation database, check build configuration")
        return 1
    known = sorted(name for name in database_files() if not NOT_OURS.search(name))
    inputs = Inputs(json.loads(DATABASE.read_text()))
    if rewrite and not known:
        print("lint: no rewrite targets in compilation database")
        return 1
    if rewrite or arguments == ["--all"]:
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
