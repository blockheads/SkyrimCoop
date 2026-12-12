"""No stack capture in the plugin goes around CrashHandler::CaptureStack (docs/re/systems/stack-walk.md)."""
import unittest
from pathlib import Path

CODE = Path(__file__).resolve().parent.parent / "Code"
LAYERS = ("hooks", "engine", "plugin", "sync", "harness")
# Only the unbuilt legacy diagnostic had a system-walk comparison. The current command uses the guarded walker.
ALLOWED = {"harness/TestHarness/CommandsMemory.cpp"}
SYSTEM_WALKS = ("RtlCaptureStackBackTrace", "CaptureStackBackTrace", "RtlWalkFrameChain", "StackWalk64")


class StackWalk(unittest.TestCase):
    def test_every_capture_uses_the_guarded_walk(self):
        found = []
        for path in sorted(path for layer in LAYERS for path in (CODE / layer).rglob("*")):
            if path.suffix not in (".cpp", ".h") or path.relative_to(CODE).as_posix() in ALLOWED:
                continue
            for number, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
                if any(name + "(" in line for name in SYSTEM_WALKS):
                    found.append(f"{path.relative_to(CODE)}:{number}")
        self.assertEqual(found, [], "use CrashHandler::CaptureStack: the system's walk faults under SKSE's stubs")

    def test_the_tools_capture_through_it(self):
        for name in ("plugin/HeapHistory.cpp", "harness/TestHarness/ActivateWatch.cpp",
                     "harness/TestHarness/AnimationTrace.cpp", "harness/TestHarness/Play/DiagnosticProbe.cpp",
                     "plugin/skse_entry.cpp"):
            self.assertIn("CrashHandler::CaptureStack(", (CODE / name).read_text(errors="replace"), name)
        # The engine's lock watch reaches it through the plugin's callback (Hooks/Diagnostics.h, set in Plugin.cpp).
        self.assertIn("HookDiagnostics::Get().CaptureStack;", (CODE / "hooks/BSCore/LockOrder.cpp").read_text(errors="replace"))
        self.assertIn(".CaptureStack = &CrashHandler::CaptureStack", (CODE / "plugin/Plugin.cpp").read_text(errors="replace"))


if __name__ == "__main__":
    unittest.main()
