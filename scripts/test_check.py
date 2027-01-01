"""The gate configures a build that was never configured, once, before any build, and trusts no incomplete run."""
import contextlib
import io
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

import check
import room

SCRIPTS = Path(__file__).resolve().parent
# Records its call (`tests ` first for the Windows tests' build, `sanitize ` for Linux's); `f` exits with $STUB_F, a build
# fails so no test binary is needed.
STUB = """#!/usr/bin/env bash
echo "${COOP_MSVC_TESTS:+tests }${COOP_SANITIZE:+sanitize }$(basename "$0") $*" >> "$(dirname "$0")/calls"
[[ $1 == f ]] && exit "${STUB_F:-0}"
exit 1
"""
# The native tests' build: scripts/xmake-linux.sh on Linux, the plugin's clang-cl in its own config on Windows.
WINDOWS = sys.platform == "win32"
NATIVE = "tests xmake-msvc.sh" if WINDOWS else "sanitize xmake-linux.sh"
PEER = NATIVE if WINDOWS else "xmake-linux.sh"
NATIVE_CONFIG = "windows-tests-config" if WINDOWS else "linux-sanitize-config"
# The PATH's bash (Git's on Windows): a bare "bash" there is System32's WSL launcher.
BASH = shutil.which("bash") or "bash"


class Configure(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        (self.root / 'scripts').mkdir()
        for name in ('check.sh', 'check.py', 'lint.py', 'room.py', 'local_paths.py', 'py'):
            shutil.copy(SCRIPTS / name, self.root / 'scripts')
        for name in ('xmake-linux.sh', 'xmake-msvc.sh'):
            stub = self.root / 'scripts' / name
            stub.write_bytes(STUB.encode())  # LF: bash reads a \r as part of the command
            stub.chmod(stub.stat().st_mode | stat.S_IEXEC)
        wine = self.root / 'proton/files/bin/wine64'
        wine.parent.mkdir(parents=True)
        wine.touch(mode=0o755)
        self.configure('linux-config')

    def configure(self, config):
        conf = self.root / 'build' / config / '.xmake' / 'linux' / 'x86_64' / 'xmake.conf'
        conf.parent.mkdir(parents=True)
        conf.touch()

    def run_check(self, *arguments, stub_f=0):
        """The wrappers' calls, the builds' job counts left out."""
        calls = self.root / 'scripts' / 'calls'
        calls.unlink(missing_ok=True)
        environment = {key: value for key, value in os.environ.items() if key != 'COOP_SKYRIM_VERSION'}
        environment |= {'STUB_F': str(stub_f), 'SKYRIM_PROTON_DIR': str(self.root / 'proton')}
        self.output = subprocess.run([BASH, self.root / 'scripts' / 'check.sh', *arguments], env=environment,
                                     capture_output=True, text=True).stdout
        return [' '.join(word for word in call.split() if not word.startswith('-j')) for call in calls.read_text().splitlines()]

    def test_unconfigured_configures_each_before_building_it(self):
        calls = self.run_check()
        for wrapper, configure, build in ((NATIVE, f'{NATIVE} f', f'{NATIVE} build -g Suites'),
                                          ('xmake-msvc.sh', 'xmake-msvc.sh f -m dev -y', 'xmake-msvc.sh build SkyrimCoopPlugin')):
            self.assertLess(calls.index(configure), calls.index(build), wrapper)
            self.assertEqual(calls.count(configure), 1)

    def test_half_made_folder_is_not_configured(self):
        (self.root / 'build' / NATIVE_CONFIG / 'clang').mkdir(parents=True)
        self.configure('msvc-config')
        self.assertIn(f'{NATIVE} f', self.run_check())

    def test_configured_skips_configure(self):
        self.configure(NATIVE_CONFIG)
        self.configure('msvc-config')
        calls = self.run_check()
        self.assertNotIn(f'{NATIVE} f', calls)
        self.assertNotIn('xmake-msvc.sh f -m dev -y', calls)

    def test_no_dll_leaves_windows_alone(self):
        self.assertFalse(any(call.startswith(('xmake-msvc.sh', 'tests ')) for call in self.run_check('--no-dll')) and not WINDOWS)

    def test_default_builds_both_dlls_and_includes_the_harness(self):
        calls = self.run_check()
        self.assertIn('xmake-msvc.sh build SkyrimCoopPlugin', calls)
        self.assertRegex(self.output, 'build loader +not run')  # the plugin's build failed
        for step in ('check harness', 'check RE notes'):
            self.assertRegex(self.output, rf'{step} +(ok|FAIL)')
        self.assertRegex(self.output, 'plugin lint +not run')  # a failed plugin build has no fresh precompiled header

    def test_native_gate_includes_tools_and_ui(self):
        calls = self.run_check('--no-dll')
        self.assertCountEqual([call for call in calls if ' project ' not in call],
                              [f'{NATIVE} f', f'{NATIVE} build -g Suites', f'{PEER} build coop_peer'])
        for step in ('run GameTests', 'build SaveTransferBench', 'build UiWorkbench', 'check UI fixtures'):
            self.assertRegex(self.output, f'{step} +not run')  # the suites' build failed
        self.assertIn('check: FAILED', self.output)

    @unittest.skipIf(WINDOWS, 'the whole gate runs them natively')
    def test_the_windows_suites_alone(self):
        calls = self.run_check('--windows-tests')
        self.assertTrue(calls[0].startswith('tests xmake-msvc.sh f -c '), calls)
        self.assertEqual(calls[1:], ['tests xmake-msvc.sh build -g Suites'])
        self.assertNotIn('check layout', self.output)

    def test_failed_configure_is_reported_and_builds_nothing(self):
        calls = self.run_check(stub_f=1)
        self.assertEqual([call for call in calls if ' build ' in call and 'coop_peer' not in call], [])
        self.assertRegex(self.output, r'configure tests +FAIL')
        self.assertRegex(self.output, r'check: FAILED \(.*configure tests')


# A Catch2 suite of three cases: it lists them, or runs those its file names, and then reports as GateReporter does.
SUITE = """import os, sys, time
if "--list-test-names-only" in sys.argv:
    sys.exit(print("one, with a comma\\ntwo\\nthree"))
names = open(sys.argv[sys.argv.index("-f") + 1]).read().splitlines()
print(*names, sep="\\n")
if os.environ.get("DIES"):
    os._exit(3)
time.sleep(float(os.environ.get("HANGS", 0)))
print("Gate", sys.argv[sys.argv.index("-n") + 1], f"cases={len(names) - bool(os.environ.get('LOSES'))} assertions=5 failed=0")
"""


class Steps(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        for name, value in (("ROOT", self.root), ("LOGS", self.root), ("CASES_A_PART", 1)):
            patcher = mock.patch.object(check, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        (self.root / "suite.py").write_text(SUITE)

    def run_steps(self, start):
        gate, output = check.Gate(), io.StringIO()
        with contextlib.redirect_stdout(output):
            start(gate)
            code = gate.finish()
        return code, output.getvalue()

    def run_suite(self, **env):
        return self.run_steps(lambda gate: gate.step("run Suite", gate.suite(
            "Linux Suite", [sys.executable, self.root / "suite.py"], "native", env)))

    def test_a_mistake_of_the_gate_itself_fails_and_stops_what_needs_it(self):
        def start(gate):
            gate.step("next", lambda log, order: None, gate.step("broken", lambda log, order: {}["missing"]))
        code, output = self.run_steps(start)
        self.assertEqual(code, 1)
        self.assertRegex(output, r"broken +FAIL(.|\n)*KeyError(.|\n)*next +not run")

    def test_every_case_runs_in_some_part(self):
        code, output = self.run_suite()
        self.assertEqual(code, 0, output)
        self.assertRegex(output, r"Linux Suite cases=3 assertions=\d+ failed=0")
        self.assertIn("one\\, with a comma", (self.root / "run-Suite.log").read_text())

    def test_a_lost_case_or_a_part_that_dies_or_hangs_fails(self):
        for env, seconds, exit_code in (({"LOSES": "1"}, 60, 0), ({"DIES": "1"}, 60, 3), ({"HANGS": "60"}, .5, 124)):
            with mock.patch.object(check, "PART_SECONDS", seconds):
                code, output = self.run_suite(**env)
            self.assertEqual(code, 1)
            self.assertIn("did not report a completed run of every case", output)
            self.assertIn(f"part 0: exit {exit_code}, 1 cases in native/Linux-Suite/0.txt", output)


class Rooms(unittest.TestCase):
    def test_commands_wait_for_memory_in_their_order(self):
        shared, began = room.Room(cores=8, gb=2), []

        def take(order, gb):
            with shared.take(order, gb=gb):
                began.append(order)
        threads = [threading.Thread(target=take, args=pair) for pair in ((3, .1), (1, 9), (2, .1))]
        with shared.take(gb=2):
            for thread in threads:
                thread.start()
            while len(shared.waiting) < 3:
                time.sleep(.001)
            self.assertEqual(began, [])
        for thread in threads:
            thread.join()
        self.assertEqual(began[0], 1)  # the first in order, though it needs the whole room
        self.assertEqual((shared.free_cores, shared.free_gb), (8, 2))


if __name__ == '__main__':
    unittest.main()
