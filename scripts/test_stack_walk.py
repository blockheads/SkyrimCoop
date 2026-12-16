"""No stack capture in the plugin goes around CrashHandler::CaptureStack (docs/re/systems/stack-walk.md)."""
import re
import unittest
from pathlib import Path

CODE = Path(__file__).resolve().parent.parent / "Code"
LAYERS = ("hooks", "engine", "plugin", "sync", "harness", "adapters", "hotreload", "vanilla_harness",
          "common", "base", "network", "encoding", "ui_models")
SYSTEM_WALK = re.compile(r"\b(?:RtlCaptureStackBackTrace|CaptureStackBackTrace|RtlWalkFrameChain|StackWalk64|StackWalkEx)\s*\(")


class StackWalk(unittest.TestCase):
    def test_every_capture_uses_the_guarded_walk(self):
        found = []
        for path in sorted(path for layer in LAYERS for path in (CODE / layer).rglob("*")):
            if path.suffix not in (".cpp", ".cc", ".cxx", ".h", ".hpp", ".inl"):
                continue
            text = path.read_text(errors="replace")
            for call in SYSTEM_WALK.finditer(text):
                line = text.count("\n", 0, call.start()) + 1
                found.append(f"{path.relative_to(CODE)}:{line}")
        self.assertEqual(found, [], "use CrashHandler::CaptureStack: the system's walk faults under SKSE's stubs")

    def test_the_tools_capture_through_it(self):
        for name in ("plugin/HeapHistory.cpp", "plugin/skse_entry.cpp", "harness/TestHarness/Play/WakeWatch.cpp",
                     "harness/TestHarness/Play/DiagnosticProbe.cpp"):
            with self.subTest(tool=name):
                self.assertIn("CrashHandler::CaptureStack(", (CODE / name).read_text(errors="replace"))
        # Suspended threads provide their own context. Both entry points use the same guarded unwind.
        self.assertIn("CrashHandler::Backtrace(", (CODE / "harness/TestHarness/Sampler.cpp").read_text())
        handler = (CODE / "plugin/CrashHandler.cpp").read_text()
        for entry in ("Backtrace", "CaptureStack"):
            with self.subTest(entry=entry):
                self.assertRegex(handler, rf"CrashHandler::{entry}" + r"\([^{]*\{[^}]*\bCaptureBacktrace\(")
        # The engine's lock watch reaches it through the plugin's callback (Hooks/Diagnostics.h, set in Plugin.cpp).
        locks = (CODE / "hooks/BSCore/LockOrder.cpp").read_text()
        self.assertGreaterEqual(locks.count("HookDiagnostics::Get().CaptureStack;"), 2)  # acquisition and report
        self.assertIn(".CaptureStack = &CrashHandler::CaptureStack", (CODE / "plugin/Plugin.cpp").read_text(errors="replace"))

    def test_the_watchdog_gets_the_held_lock_dump_through_the_plugin(self):
        # A connected service alone left hang reports without the locks a thread held or was waiting for.
        plugin = (CODE / "plugin/Plugin.cpp").read_text()
        self.assertIn(".SetHangDiagnostic = &CrashHandler::SetHangDiagnostic", plugin)
        locks = (CODE / "hooks/BSCore/LockOrder.cpp").read_text()
        initializer = locks.partition("Hooks::Initializer s_lockOrderHooks")[2]
        self.assertIn("HookDiagnostics::Get().SetHangDiagnostic", initializer)
        self.assertIn("setDump(&LogHeldLocks)", initializer)
        watchdog = (CODE / "plugin/CrashHandler.cpp").read_text().partition("DWORD WINAPI HangWatchdog")[2]
        self.assertLess(watchdog.index("ResumeThread(cMainThread)"), watchdog.index("s_hangDiagnostic.load()"))
        self.assertIn("pDiagnostic()", watchdog)


if __name__ == "__main__":
    unittest.main()
