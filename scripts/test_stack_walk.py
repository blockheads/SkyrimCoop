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


if __name__ == "__main__":
    unittest.main()
