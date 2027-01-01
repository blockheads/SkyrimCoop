#!/usr/bin/env python3
"""The C++ lint (docs/design/lint.md): clang-tidy with the checks and AST rules of Code/.clang-tidy, and our text
rules. Fails on any warning in our code; prints how many NOLINT marks the code holds. Part of scripts/check.sh.
  scripts/lint.py                      # what the gate lints: the native tests' build and the plugin's
  scripts/lint.py --native | --plugin  # one of the two builds
  scripts/lint.py FILE...              # these files
  scripts/lint.py --fix [FILE...]      # merge the anonymous namespaces it safely can (every .cpp by default)
A clean file is skipped until its text, a header it includes, its command or the rules change; every checkout shares
the clean results. A test is linted again when it changes itself, not when a header it includes does."""
import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path

from room import Room

ROOT = Path(__file__).resolve().parent.parent
LLVM = ROOT / "build/toolchains/LLVM/bin"
DATABASES = ROOT / "build/lint"  # a folder each side: its files' compile commands, readable by clang-tidy
TARGETS = {"native": {"Network", "SkyrimCoopRules", "SkyrimCoopSync", "SkyrimSaveTransfer", "SkyrimEncoding",
                      "UnitTests", "HostAuthorityTests", "GameTests", "TPTests"},
           "plugin": {"SkyrimCoopObjects", "SkyrimCoopPlugin", "SkyrimCoopLoader"}}
KEPT_DAYS = 30  # a clean result nothing asked for since is forgotten
GB_A_FILE = .7
NOT_OURS = re.compile(r"(^|/)(Code/external|\.xmake|build/toolchains)/|^/usr/")
WARNING = re.compile(r"^(?P<path>[^\s:(]+)[:(](?P<line>\d+)[:,](?P<col>\d+)\)?:? (?:warning|error): (?P<text>.*)$")
RULE_TEXT = {
    "anonymous_reopened": "an anonymous namespace closed and opened again with nothing between that must be outside "
                          "(merge them)",
    "loose_trampoline": "a hook by trampoline variable: a hook struct (Hooks/Detour.h, Hooks::Install) instead",
}


def relative(path):
    path = Path(path)
    return path.relative_to(ROOT).as_posix() if path.is_absolute() and path.is_relative_to(ROOT) else path.as_posix()


def external(path):
    return "/.xmake/packages/" in path or path.startswith(("Code/external", str(ROOT / "Code/external")))


def object_of(arguments):
    """The object a command writes: build/.objs/<target>/<platform>/<arch>/<mode>/<source>.obj."""
    after = dict(zip(arguments, arguments[1:]))
    return (after.get("-o") or next((a[3:] for a in arguments if a.startswith("-Fo")), "")).replace("\\", "/")


def target_of(arguments):
    found = re.search(r"\.objs/(\w+)/", object_of(arguments))
    return found[1] if found else None


def lint_arguments(side, arguments):
    """The build's command for clang-tidy: no outputs, warnings not errors, libraries' headers as system ones. The
    plugin's precompiled header stays: its files count on it, and the lint's own compiler made it. The native build's
    only save it time: a file is linted with what it includes itself."""
    dropped, header = ["-Yc", "-Fd", "-Fo", "-Fp"], None
    if side == "native":
        dropped += ["-Yu", "-FI"]
        arguments = [a for flag, a in zip(["", *arguments], arguments) if "-include" not in (flag, a)]
    else:
        if built := re.match(r".*/\.objs/\w+/\w+/\w+/\w+/", object_of(arguments)):
            header = next((ROOT / built[0]).glob("gens/**/*.pch"), None)
        if not header:
            dropped.append("-Yu")
    kept = [a for a in arguments if not a.startswith(tuple(dropped)) and a not in ("-WX", "-Werror", "-Zi", "-FS", "/Gy")]
    if "clang-cl" in kept[0]:
        kept[0] = str(LLVM / "clang-cl")
        kept[1:1] = ["/winsysroot", str(ROOT / "build/toolchains/winsysroot")] + ([f"-Fp{header}"] if header else [])
        return [f"/external:I{a[2:]}" if a.startswith("-I") and external(a[2:]) else a for a in kept]
    kept[0] = str(LLVM / "clang++")
    return [f"-isystem{a[2:]}" if a.startswith("-I") and external(a[2:]) else a for a in kept
            if not a.startswith("-mfpu")]


def database(side, targets):
    """The commands of a side's files (all of its targets' with none named), written for clang-tidy too; None when
    the build is not configured."""
    windows = sys.platform == "win32"
    wrapper = "xmake-linux.sh" if side == "native" and not windows else "xmake-msvc.sh"
    env = {name: value for name, value in os.environ.items() if name not in ("COOP_MSVC_TESTS", "COOP_SANITIZE")}
    if side == "native":  # the tests' own configuration, as scripts/check.py builds them
        env["COOP_MSVC_TESTS" if windows else "COOP_SANITIZE"] = "1"
    file = DATABASES / side / "compile_commands.json"
    if subprocess.run([shutil.which("bash") or "bash", str(ROOT / "scripts" / wrapper), "project", "-k", "compile_commands",
                       str(file.parent)], cwd=ROOT, env=env, capture_output=True).returncode:
        return None
    entries = []
    for entry in json.loads(file.read_text()):
        arguments = entry.get("arguments") or shlex.split(entry["command"])
        if not NOT_OURS.search(relative(Path(entry["directory"]) / entry["file"])) and \
                (not targets or target_of(arguments) in targets):
            entries.append({**entry, "arguments": lint_arguments(side, arguments)})
            entries[-1].pop("command", None)
    file.write_text(json.dumps(entries, indent=1))
    return entries


def analyzer(setting):
    return [f"--extra-arg={argument}" for argument in ("-Xclang", "-analyzer-config", "-Xclang", setting)]


# The analyzer gives a function up after this many steps (225000 by default). Most that need more never finish either way:
# it missed none of 343 seeded null-pointer bugs that the default finds, in half the time (docs/design/lint.md).
STEPS = analyzer("max-nodes=40000")
# A test's REQUIRE ends its case, which clang-tidy can't see: an optional read after it is checked. Tests make bad enum
# values on purpose, and CHECK names its expression twice, a move in it too (bugprone-use-after-move knows better).
# The sanitizers run every test, so the analyzer looks at each of its functions alone: following the fixtures took up to
# a minute a file.
TESTS = re.compile(r"(^Code/tests/|_tests\.cpp$|^Code/ui_workbench/)")
FOR_TESTS = ["--checks=-bugprone-unchecked-optional-access,-clang-analyzer-optin.core.EnumCastOutOfRange,"
             "-clang-analyzer-cplusplus.Move", *analyzer("ipa=none")]


def tidy_command(side, path):
    return ["nice", str(LLVM / "clang-tidy"), "-p", str(DATABASES / side), "--quiet", "--experimental-custom-checks",
            *STEPS, *(FOR_TESTS if TESTS.search(path) else []), path]


# Only intercept bodies inherit the forwarding complexity limit. Clang also diagnoses
# definitions in headers parsed with that same limit, even from unrelated folders.
COMPLEXITY = "readability-function-cognitive-complexity"
INTERCEPTS = "Code/hooks/Intercepts/"


def tidy(side, path):
    result = subprocess.run(tidy_command(side, path), cwd=ROOT, capture_output=True, text=True)
    if result.returncode and re.search("precompiled|PCH", result.stdout):  # older than a header in it: do without
        result = subprocess.run([*tidy_command(side, path), "--extra-arg=/Y-"], cwd=ROOT, capture_output=True, text=True)
    found, seen = [], 0
    for line in result.stdout.splitlines():
        match = WARNING.match(line)
        if match:
            seen += 1
            if COMPLEXITY in match["text"] and not relative(match["path"]).startswith(INTERCEPTS):
                continue
            # A compile error anywhere still means we could not check this file.
            if not NOT_OURS.search(relative(match["path"])) or "clang-diagnostic-error" in match["text"]:
                found.append(f"{relative(match['path'])}:{match['line']}: {match['text']}")
        elif line.startswith(("error: ", "fatal error: ")):
            found.append(f"{path}: {line}")
    # Killed, crashed or failed with nothing to show: not clean.
    if result.returncode < 0 or (result.returncode and not seen and not found):
        found.append(f"{path}: clang-tidy failed (exit {result.returncode})")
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


# Trampolines live only inside the typed detour implementation.
LOOSE_TRAMPOLINE = re.compile(r"\bHooks::TrampolineOf<|\bHOOK_ID(?:_IMMEDIATE)?\(")
TRAMPOLINE_HEADERS = {"Code/hooks/Hooks/FunctionHook.h", "Code/hooks/Hooks/Detour.h"}


def loose_trampolines(path, text):
    if path in TRAMPOLINE_HEADERS:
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


INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


class Inputs:
    """What a file's lint depends on: its command, its text and our headers it includes (every #include, whatever
    the #if around it: a superset is safe), and the lint's own rules."""

    def __init__(self, database):
        self.commands = {}
        for entry in database:
            file = relative(Path(entry["directory"]) / entry["file"])
            self.commands.setdefault(file, []).append(entry["arguments"])
        self.files, self.includes = {}, {}
        rules = sorted((ROOT / "Code").rglob(".clang-tidy")) + [Path(__file__)]
        tools = str((LLVM / "clang-tidy").stat().st_mtime_ns).encode()  # a new LLVM checks more
        self.rules = hashlib.sha256(tools + b"".join(path.read_bytes() for path in rules)).digest()

    def file(self, path):
        """A file's digest and the names it includes."""
        if path not in self.files:
            try:
                text = (ROOT / path).read_bytes()
            except OSError:
                text = b""
            self.files[path] = hashlib.sha256(text).digest(), INCLUDE.findall(text.decode(errors="replace"))
        return self.files[path]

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
        return tuple(relative(ROOT / d) for d in found if not external(d) and (ROOT / d).is_relative_to(ROOT))

    def forced(self, arguments):
        """The headers a command includes before the file."""
        return [a[3:] for a in arguments if a.startswith(("-FI", "/FI"))]

    def included(self, path, directories):
        """The files of ours a file includes, under a command's include directories."""
        known = self.includes.setdefault(directories, {})
        if path not in known:
            known[path] = [found for name in self.file(path)[1] if (found := self.resolve(name, path, directories))]
        return known[path]

    def resolve(self, name, by, directories):
        candidates = (os.path.normpath(os.path.join(folder, name)) for folder in (os.path.dirname(by), *directories))
        return next((relative(path) for path in candidates if os.path.isfile(ROOT / path)), None)

    def reads(self, file):
        """Two targets can resolve the same include to different headers."""
        seen = set()
        for arguments in self.commands.get(file, [[]]):
            directories, mine = self.directories(arguments), set()
            pending = [file] + [found for name in self.forced(arguments) if (found := self.resolve(name, "", directories))]
            while pending:
                if (path := pending.pop()) not in mine:
                    mine.add(path)
                    pending += self.included(path, directories)
            seen |= mine
        return seen

    def keys(self):
        """{file: what its result depends on}. A test is linted when it changes itself, and the first test that
        includes a header of the tests answers for that header."""
        keys, answered = {}, set()
        for file in sorted(self.commands):
            reads = self.reads(file)
            if TESTS.search(file):
                reads = {path for path in reads if TESTS.search(path)} - answered | {file}
                answered |= reads
            # Xmake can list the targets in any order. Keep the arguments inside each command in order. The same file
            # in another checkout has the same key, precompiled header or not.
            commands = sorted([a.replace(str(ROOT), "") for a in arguments if not a.startswith(("-Yu", "-Fp"))]
                              for arguments in self.commands[file])
            digest = hashlib.sha256(self.rules + json.dumps(commands).encode())
            for path in sorted(reads):
                if path.startswith("Code/"):  # not what the build generates
                    digest.update(path.encode() + self.file(path)[0])
            keys[file] = digest.hexdigest()
        return keys


def clean_results():
    """A file for every clean result, named by its key: the main checkout's, for every checkout."""
    git = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=ROOT, capture_output=True,
                         text=True)
    folder = (Path(git.stdout.strip()).parent if not git.returncode else ROOT) / "build/lint/clean"
    folder.mkdir(parents=True, exist_ok=True)
    for result in folder.iterdir():
        if result.stat().st_mtime < time.time() - KEPT_DAYS * 86400:
            result.unlink(missing_ok=True)
    return folder


def lint(side, file):
    return layout(file) + tidy(side, file)


def run(units, room, order=0):
    """Every unit's problems ({(side, file): key}); a clean one is remembered at once, and skipped while its key holds."""
    clean = clean_results()
    todo = []
    for unit, key in units.items():
        if (clean / key).exists():
            (clean / key).touch()
        else:
            todo.append(unit)

    def check(unit):
        with room.take(order, gb=GB_A_FILE):
            hits = lint(*unit)
        if not hits:
            (clean / units[unit]).touch()
        return hits
    todo.sort(key=lambda unit: -(ROOT / unit[1]).stat().st_size)  # the longest first
    with concurrent.futures.ThreadPoolExecutor(room.cores) as pool:
        return len(todo), sorted({hit for hits in pool.map(check, todo) for hit in hits})


def listed(files, sides):
    """The units of these files, or of every file the gate lints, and what could not be listed."""
    units, problems = {}, []
    for side in sides:
        if entries := database(side, None if files else TARGETS[side]):
            units |= {(side, file): key for file, key in Inputs(entries).keys().items() if not files or file in files}
        else:
            problems.append(f"lint: no compile commands for the {side} build, check its configuration")
    return units, problems or [f"lint: no build compiles {name}" for name in sorted(set(files) - {file for _, file in units})]


def report(units, problems, room, order=0):
    """The lint's findings and its summary, and whether it passed."""
    linted, hits = run(units, room, order)
    hits = problems + hits
    return [*hits, f"lint: {len(units)} files ({len(units) - linted} unchanged since clean), {len(hits)} problems; "
                   f"{nolint_count()} NOLINT marks in the code"], not hits


def main(arguments):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*", metavar="FILE")
    parser.add_argument("--fix", action="store_true")
    for side in TARGETS:
        parser.add_argument(f"--{side}", dest="sides", action="append_const", const=side)
    options = parser.parse_args(arguments)
    files = [relative(Path(name).resolve()) for name in options.files]
    if options.fix:
        return fix_main(files)
    lines, passed = report(*listed(files, options.sides or TARGETS), Room())
    print("\n".join(lines))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
