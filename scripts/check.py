#!/usr/bin/env python3
"""The offline gate for code and harness changes (docs/design/testing.md). Logs live under build/check.
  scripts/check.sh                  native tests and tools, Windows suites, plugin, loader and lint
  scripts/check.sh --no-dll         native tests, tools, harness checks and handler lint
  scripts/check.sh --windows-tests  the Windows suites alone
Each step starts when what it needs has passed, and its commands run at once as far as the machine has room."""
import argparse
import collections
import concurrent.futures
import itertools
import math
import os
import re
import shutil
import subprocess
import sys
import threading
import time
import traceback
from pathlib import Path

import lint
from room import Room

ROOT = Path(__file__).resolve().parent.parent
LOGS = ROOT / "build/check"
WINDOWS = sys.platform == "win32"
BASH = shutil.which("bash") or "bash"  # Git's on Windows: a bare "bash" there is System32's WSL launcher
PLATFORM = "Windows" if WINDOWS else "Linux"
SUITES = ("GameTests", "UnitTests", "HostAuthorityTests", "TPTests")
CASES_A_PART = 60
PART_SECONDS = 300  # a case that hangs fails its part

# The build configurations: (wrapper, its environment, the folder its settings live in). Linux builds the native tests
# with clang 18 under ASan and UBSan (any report fails its suite); Windows (Git Bash) with the plugin's clang-cl.
WINDOWS_TESTS = "xmake-msvc.sh", {"COOP_MSVC_TESTS": "1"}, "build/windows-tests-config"
NATIVE = WINDOWS_TESTS if WINDOWS else ("xmake-linux.sh", {"COOP_SANITIZE": "1"}, "build/linux-sanitize-config")
PEER = NATIVE if WINDOWS else ("xmake-linux.sh", {}, "build/linux-config")  # the build the duo starts is not sanitized
BINARIES = ROOT / ("build/windows/x64/debug" if WINDOWS else "build/sanitize/linux/x86_64/debug")


class Failed(Exception):
    """A step's reason to fail, added to its log."""


class Gate:
    def __init__(self):
        self.room, self.pool = Room(), concurrent.futures.ThreadPoolExecutor(64)
        self.start, self.failed, self.steps = time.monotonic(), [], []
        self.locks, self.order = collections.defaultdict(threading.Lock), itertools.count()
        # Three builds can run at once (the tests', the Windows tests' and the plugin's), at .4 GB a compiler.
        self.jobs = max(2, min(12, int(self.room.gb / 3 / .4)))

    def step(self, name, work, *needs):
        """Runs `work(log, order)` once the steps it needs have passed. It returns a line to show, or raises Failed."""
        log, order = LOGS / f"{name.replace(' ', '-')}.log", next(self.order)

        def run():
            if not all([need.result() for need in needs]):
                print(f"  {name:<24} not run", flush=True)
                return False
            begin, shown, error = time.monotonic(), None, None
            with log.open("w", encoding="utf-8", errors="replace") as out:
                try:
                    shown = work(out, order)
                except Failed as failure:
                    error = failure
                    print(failure, file=out)
                except Exception:  # the gate's own mistake is no pass
                    error = traceback.format_exc()
                    print(error, file=out)
            result = f"{'FAIL' if error else 'ok':<5} {time.monotonic() - begin:3.0f}s"
            print(f"  {name:<24} {result}" + (f"  ({log.relative_to(ROOT)})\n{excerpt(log)}" if error else "")
                  + (f"\n      {shown}" if shown else ""), flush=True)
            if error:
                self.failed.append(name)
            return not error
        self.steps.append(self.pool.submit(run))
        return self.steps[-1]

    def run(self, command, log, order, env=(), cores=1, gb=.3, seconds=None):
        """One command's exit code (124 out of time, as `timeout` has it), its output in the log."""
        with self.room.take(order, cores, gb):
            log.flush()
            try:
                return subprocess.run([str(part) for part in command], cwd=ROOT, env={**os.environ, **dict(env)}, stdout=log,
                                      stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=seconds).returncode
            except subprocess.TimeoutExpired:
                print(f"stopped: still running after {seconds} s", file=log)
                return 124

    def command(self, *command, **options):
        """The work of a step that is one command."""
        def work(log, order):
            if code := self.run(command, log, order, **options):
                raise Failed(f"exit {code}")
        return work

    def xmake(self, configuration, *arguments, building=True):
        """The work of an xmake step: a configuration does one thing at a time."""
        wrapper, env, folder = configuration
        lock = self.locks[folder]
        room = {"cores": self.room.cores // 4, "gb": self.jobs / 4} if building else {}  # few use all their jobs for long
        command = self.command(BASH, f"scripts/{wrapper}", *arguments, env=env, **room)

        def work(log, order):
            with lock:
                command(log, order)
        return work

    def build(self, configuration, *target):
        return self.xmake(configuration, "build", f"-j{self.jobs}", *target)

    def parts(self, count, work):
        """The results of `work(0)` to `work(count - 1)`, run at once."""
        with concurrent.futures.ThreadPoolExecutor(count) as pool:
            return list(pool.map(work, range(count)))

    def suite(self, label, command, folder, env=(), gb=.5):
        """The work of a suite: its cases in parts, each its own process. Together they must run every case it lists."""
        def work(log, order):
            with self.room.take(order, gb=gb):
                listed = subprocess.run([*map(str, command), "--list-test-names-only"], cwd=ROOT, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL, env={**os.environ, **dict(env)})
            names = [line.strip() for line in listed.stdout.decode(errors="replace").splitlines() if line.strip()]
            count = max(1, min(self.room.cores, math.ceil(len(names) / CASES_A_PART)))
            files = LOGS / folder / label.replace(" ", "-")
            shutil.rmtree(files, ignore_errors=True)
            files.mkdir(parents=True)

            def part(index):
                mine, cases, output = names[index::count], files / f"{index}.txt", files / f"{index}.log"
                # Catch2 v2 ends a name at a comma, even a quoted one.
                cases.write_text("\n".join(re.sub(r'([\\,\["])', r"\\\1", name) for name in mine), encoding="utf-8")
                with output.open("w") as out:
                    code = self.run([*command, "-f", cases.relative_to(ROOT), "-r", "coop", "-n", label, "--use-colour", "no"],
                                    out, order, env, gb=gb, seconds=PART_SECONDS)
                text = output.read_text(errors="replace")
                done = re.search(rf"^Gate {label} cases=(\d+) assertions=(\d+) failed=0\s*$", text, re.M)
                complete = not code and done and int(done[1]) == len(mine) > 0
                return text, int(done[2]) if complete else None, f"part {index}: exit {code}, {len(mine)} cases in {cases.relative_to(ROOT)}"
            results = self.parts(count, part)
            log.write("".join(text for text, _, _ in results))
            if wrong := [what for _, assertions, what in results if assertions is None]:
                raise Failed(f"{label} did not report a completed run of every case ({'; '.join(wrong)})")
            return f"{label} cases={len(names)} assertions={sum(assertions for _, assertions, _ in results)} failed=0"
        return work

    def python_tests(self, modules):
        """The work of the scripts' own tests, in parts, each with its own duo home: never the machine's lock or run
        history."""
        def work(log, order):
            if not modules:
                raise Failed("no tests found")
            count = min(12, len(modules), self.room.cores)
            largest = sorted(modules, key=lambda path: -path.stat().st_size)

            def part(index):
                home = LOGS / "duo-home" / f"{order}-{index}"
                shutil.rmtree(home, ignore_errors=True)
                home.mkdir(parents=True)
                names = [path.relative_to(ROOT / "scripts").with_suffix("").as_posix().replace("/", ".") for path in largest[index::count]]
                with (home / "log").open("w") as out:
                    code = self.run([sys.executable, "-m", "unittest", "-q", *names], out, order,  # they mostly wait
                                    {"COOP_DUO_HOME": str(home), "PYTHONPATH": str(ROOT / "scripts")}, cores=.25)
                return code, (home / "log").read_text(errors="replace")
            results = self.parts(count, part)
            log.write("".join(text for _, text in results))
            if any(code for code, _ in results):
                raise Failed("a test failed")
            ran = [int(count) for _, text in results for count in re.findall(r"^Ran (\d+) test", text, re.M)]
            return f"{sum(ran)} tests"
        return work

    def lint(self, side, configuration):
        """The work of a lint step. It lists its files when no build of theirs holds xmake's lock, so start it before the
        build; it lints them in the room everything else leaves."""
        lock = self.locks[configuration[2]]

        def work(log, _):
            with lock:
                listed = lint.listed([], [side])
            lines, passed = lint.report(*listed, self.room, order=1000)
            print("\n".join(lines), file=log)
            if not passed:
                raise Failed("")
            return lines[-1]
        return work

    def finish(self):
        concurrent.futures.wait(self.steps)
        seconds = f"{time.monotonic() - self.start:.0f}s"
        print(f"check: FAILED ({' '.join(self.failed)}) in {seconds}" if self.failed else f"check: passed in {seconds}")
        return 1 if self.failed else 0


def excerpt(log):
    """The failed checks or the compiler's errors, else the end of the log."""
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    shown = lines[-40:]
    for sign, after, most in (("CRT invalid parameter", 33, 200), ("FAILED:|error:|never happened", 6, 40)):
        if at := [index for index, line in enumerate(lines) if re.search(sign, line)]:
            shown = [lines[i] for i in sorted({i for index in at for i in range(index, index + after + 1)}) if i < len(lines)][:most]
            break
    return "\n".join(f"      {line}" for line in shown)


def docs_only():
    """Only Markdown or RE journals differ from origin/dev (committed, staged, unstaged or new)."""
    def git(*arguments):
        return subprocess.run(["git", *arguments], cwd=ROOT, capture_output=True, text=True).stdout.split("\n")
    base = git("merge-base", "HEAD", "origin/dev")[0]
    files = {name for name in git("diff", "--name-only", base) + git("ls-files", "--others", "--exclude-standard") if name} if base else ()
    return bool(files) and all(re.search(r"\.md$|^docs/re/journal/", name) for name in files)


def configured(folder):
    """xmake writes xmake.conf last, after the packages install; its folder is under the host's name."""
    return any((ROOT / folder).glob(".xmake/*/*/xmake.conf"))


def wine():
    """The command and environment that run a Windows suite under Proton: the plugin's static CRT without Steam,
    Skyrim or a game prefix."""
    from local_paths import STEAM_LIBRARY, setting
    proton = Path(setting("SKYRIM_PROTON_DIR", STEAM_LIBRARY / "Proton 10.0")) / "files"
    libraries = [str(proton / "lib64"), str(proton / "lib"), *filter(None, [os.environ.get("LD_LIBRARY_PATH")])]
    return proton / "bin/wine64", {
        "WINEPREFIX": str(ROOT / "build/wine-msvc-tests"), "WINEARCH": "win64", "WINEDEBUG": "-all", "WINEESYNC": "0",
        "WINEFSYNC": "0", "WINEDLLOVERRIDES": "mscoree,mshtml=;winedbg.exe=d", "LD_LIBRARY_PATH": ":".join(libraries),
        "PATH": f"{proton / 'bin'}:{os.environ['PATH']}"}


def windows_tests(gate):
    """The four suites with the plugin's clang-cl, MSVC library and static CRT, under Proton."""
    program, env = wine()
    # Without address randomization: Proton kills 1 process in 4096 with it (docs/design/testing.md, Windows test gate).
    fixed = "setarch", "x86_64", "-R", program

    def refresh(log, order):
        if not os.access(program, os.X_OK):
            raise Failed(f"Missing {program}. Set SKYRIM_PROTON_DIR to the Proton directory containing files/bin/wine64.\n"
                         "For native checks alone use scripts/check.sh --no-dll.")
        # Discard stale SDK, runtime and instrumentation options. Keep the object tree for incremental builds.
        gate.xmake(WINDOWS_TESTS, "f", "-c", f"--sdk={ROOT / 'build/toolchains/winsysroot'}", "-o",
                   ROOT / "build/windows-tests", building=False)(log, order)
        gate.build(WINDOWS_TESTS, "-g", "Suites")(log, order)
    built = gate.step("build Windows tests", refresh)
    for suite in SUITES:
        gate.step(f"Windows {suite}", gate.suite(f"Windows {suite}", [*fixed, ROOT / f"build/windows-tests/windows/x64/debug/{suite}.exe"],
                                                 "windows", env, gb=.1), built)


def native_tests(gate):
    """The four suites on this machine, and the checks that read what they ran."""
    ready = [] if configured(NATIVE[2]) else [gate.step("configure tests", gate.xmake(NATIVE, "f"))]
    gate.step("handler lint", gate.lint("native", NATIVE), *ready)
    built = gate.step("build tests", gate.build(NATIVE, "-g", "Suites"), *ready)
    program = {name: BINARIES / f"{name}{'.exe' if WINDOWS else ''}" for name in (*SUITES, "UiWorkbench")}
    ran = [gate.step(f"run {suite}", gate.suite(f"{PLATFORM} {suite}", [program[suite]], "native"), built) for suite in SUITES]
    gate.step("game requirements", gate.command(sys.executable, "scripts/check_game_requirements.py", program["GameTests"]), built)
    gate.step("check sections", gate.command(sys.executable, "scripts/check_sections.py",
                                             *(LOGS / f"run-{suite}.log" for suite in SUITES)), *ran)
    gate.step("build SaveTransferBench", gate.build(NATIVE, "SaveTransferBench"), built)
    workbench = gate.step("build UiWorkbench", gate.build(NATIVE, "UiWorkbench"), built)
    gate.step("check UI fixtures", gate.command(program["UiWorkbench"], "--check"), workbench)
    peer = [] if configured(PEER[2]) else [gate.step("configure coop_peer", gate.xmake(PEER, "f"))]
    gate.step("build coop_peer", gate.build(PEER, "coop_peer"), *peer)


def source_checks(gate, runtime):
    python = [sys.executable]
    for name, *command in (("rewrite coverage", *python, "scripts/rewrite_coverage.py", "--gate"),
                           ("check Python", "ruff", "check", "scripts"),
                           ("check scenario origins", *python, "scripts/check_scenarios.py"),
                           ("check affected tags", *python, "scripts/coop_test.py", "affected", "--check"),
                           ("check layout", *python, "scripts/check_layout.py", "--strict"),
                           ("check copy ratchets", *python, "scripts/check_copy_flag.py"),
                           ("check dialogue place", *python, "scripts/check_dialogue_place.py"),
                           ("check RE notes", *python, "scripts/check_re.py")):
        gate.step(name, gate.command(*command))
    # Some tests in test_skyrim_runtime explicitly switch to the other runtime.
    gate.step("check scripts", gate.python_tests([path for path in (ROOT / "scripts").glob("test_*.py")
                                                  if path.name != "test_skyrim_runtime.py" or runtime == "1.6.1170"]))
    gate.step("check harness", gate.python_tests(list((ROOT / "scripts/coop_harness").rglob("test*.py"))))


def plugin(gate, runtime):
    configuration = "xmake-msvc.sh", {}, "build/msvc-config" + ("-1.6.1170" if runtime == "1.6.1170" else "")
    ready = [] if configured(configuration[2]) else [gate.step("configure Windows", gate.xmake(configuration, "f", "-m", "dev", "-y"))]
    built = gate.step("build plugin", gate.build(configuration, "SkyrimCoopPlugin"), *ready)
    gate.step("plugin lint", gate.lint("plugin", configuration), built)  # reads the precompiled header this made
    gate.step("build loader", gate.build(configuration, "SkyrimCoopLoader"), built)
    gate.step("check dead code", gate.command(sys.executable, "scripts/dead_code.py", cores=8, gb=1), built)


def main(arguments):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--no-dll", action="store_true", help="leave out Proton, both DLLs, the link check and the plugin's lint")
    parser.add_argument("--windows-tests", action="store_true", help="the Windows suites alone (Linux, under Proton)")
    parser.add_argument("--rewrite", action="store_true", help=argparse.SUPPRESS)  # older worktrees' commands
    options = parser.parse_args(arguments)
    for name in ("COOP_MSVC_TESTS", "COOP_SANITIZE", "WINELOADER", "WINESERVER"):  # each step sets its own
        os.environ.pop(name, None)
    runtime = os.environ.get("COOP_SKYRIM_VERSION", "latest").replace("latest", "1.7.104")
    if runtime not in ("1.7.104", "1.6.1170"):  # only an explicit compatibility run selects the separate configuration
        parser.error(f"unknown runtime: {runtime}")
    os.environ["COOP_SKYRIM_VERSION"] = runtime
    if options.windows_tests and (WINDOWS or runtime != "1.7.104"):
        parser.error("the Windows suites run here on Linux, for Steam 1.7.104 (in Git Bash the whole gate runs them natively)")
    if os.environ.get("CHECK_FORCE") != "1" and docs_only():
        print("check: only docs (.md, RE journals) changed since origin/dev; skipped (CHECK_FORCE=1 runs it all)", flush=True)
        return max(subprocess.run([sys.executable, *command], cwd=ROOT).returncode
                   for command in (["scripts/check_layout.py", "--strict"], ["scripts/check_re.py"]))
    LOGS.mkdir(parents=True, exist_ok=True)
    lock = (LOGS / "gate.lock").open("w")
    if not WINDOWS:
        import fcntl
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            print("A check is already running in this checkout.", file=sys.stderr)
            return 1
        os.nice(10)  # it fills the machine: the desktop and a running duo come first
    gate = Gate()
    print(f"check: offline suites, {runtime}", flush=True)
    if not options.windows_tests:
        source_checks(gate, runtime)
        native_tests(gate)
    if not options.no_dll and not WINDOWS and runtime == "1.7.104":
        windows_tests(gate)
    if not options.no_dll and not options.windows_tests:
        plugin(gate, runtime)
    return gate.finish()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
