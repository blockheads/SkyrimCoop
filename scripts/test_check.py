"""check.sh configures a build that was never configured, once, before any build."""
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent
# Records its call (`tests ` first for the Windows tests' build, `sanitize ` for Linux's); `f` exits with $STUB_F, a build fails so no test
# binary is needed.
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
        for name in ('check.sh', 'py'):
            shutil.copy(SCRIPTS / name, self.root / 'scripts')
        for name in ('xmake-linux.sh', 'xmake-msvc.sh'):
            stub = self.root / 'scripts' / name
            stub.write_bytes(STUB.encode())  # LF: bash reads a \r as part of the command
            stub.chmod(stub.stat().st_mode | stat.S_IEXEC)

        self.configure('linux-config')

    def configure(self, config):
        conf = self.root / 'build' / config / '.xmake' / 'linux' / 'x86_64' / 'xmake.conf'
        conf.parent.mkdir(parents=True)
        conf.touch()

    def run_check(self, *arguments, stub_f=0):
        calls = self.root / 'scripts' / 'calls'
        calls.unlink(missing_ok=True)
        environment = {key: value for key, value in os.environ.items() if key != 'COOP_SKYRIM_VERSION'}
        environment['STUB_F'] = str(stub_f)
        self.output = subprocess.run([BASH, self.root / 'scripts' / 'check.sh', *arguments], env=environment,
                                     capture_output=True, text=True).stdout
        return calls.read_text().splitlines()

    def test_unconfigured_configures_both_before_building(self):
        calls = self.run_check()
        self.assertEqual(calls[:2], [f'{NATIVE} f', 'xmake-msvc.sh f -m dev -y'])
        self.assertTrue(calls[2].startswith(f'{NATIVE} build'))
        self.assertEqual(sum(' f' in call for call in calls), 2)

    def test_half_made_folder_is_not_configured(self):
        (self.root / 'build' / NATIVE_CONFIG / 'clang').mkdir(parents=True)
        self.configure('msvc-config')
        self.assertEqual(self.run_check()[0], f'{NATIVE} f')

    def test_configured_skips_configure(self):
        self.configure(NATIVE_CONFIG)
        self.configure('msvc-config')
        self.assertFalse(any(' f' in call for call in self.run_check()))

    def test_no_dll_leaves_windows_alone(self):
        self.assertFalse(any(call.startswith('xmake-msvc.sh') for call in self.run_check('--no-dll')))

    def test_default_builds_both_dlls_and_includes_the_harness(self):
        calls = self.run_check()
        self.assertIn('xmake-msvc.sh build -j8 SkyrimCoopPlugin', calls)
        self.assertIn('xmake-msvc.sh build -j8 SkyrimCoopLoader', calls)
        self.assertIn('check harness', self.output)
        self.assertIn('check RE notes', self.output)
        self.assertNotIn('plugin lint', self.output)  # Failed plugin builds have no fresh compile database.
        self.assertEqual(self.run_check('--rewrite'), calls)

    def test_native_gate_includes_tools_and_ui(self):
        calls = self.run_check('--rewrite', '--no-dll')
        self.assertEqual(calls, [f'{NATIVE} f', *(f'{NATIVE} build -j8 {name}' for name in
                                                 ('UnitTests', 'HostAuthorityTests', 'TPTests', 'GameTests')),
                                 f'{PEER} build -j8 coop_peer',
                                 *(f'{NATIVE} build -j8 {name}' for name in ('SaveTransferBench', 'UiWorkbench'))])
        self.assertIn("check affected tags", self.output)
        self.assertIn("FAILED", self.output)

    def test_failed_configure_is_reported_and_builds_nothing(self):
        calls = self.run_check(stub_f=1)
        self.assertFalse(any('build' in call for call in calls))
        self.assertIn('FAIL', self.output)
        self.assertIn('check: FAILED (configure tests', self.output)

    def test_step_name_prints_before_its_result(self):
        self.run_check()
        self.assertLess(self.output.index('configure tests          ...'),
                        self.output.index('configure tests          ok'))


if __name__ == '__main__':
    unittest.main()
