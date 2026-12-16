"""Copy simulation checks. Port coverage is tested with the other layer rules."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_copy_flag  # noqa: E402


def tree(files):
    directory = tempfile.TemporaryDirectory()
    for name, text in files.items():
        path = Path(directory.name) / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    return directory


class CopyOwnership(unittest.TestCase):
    def test_no_directory_bypasses_the_flag_check(self):
        for folder in ("engine", "hooks/Copy", "hooks/Intercepts", "adapters", "sync/copy", "sync/core",
                       "sync/holders/rules", "plugin"):
            with self.subTest(folder=folder), tree({f"Code/{folder}/Test.cpp": "if (actor.IsCopy()) return;"}) as root:
                self.assertEqual(len(list(check_copy_flag.mentions(Path(root)))), 1)

    def test_intercepts_cannot_dispatch_by_actor_side(self):
        call = "return actor->Copy(id);"
        with tree({"Code/hooks/New.cpp": call, "Code/engine/Actor.h": call, "Code/sync/core/A.cpp": call,
                   "Code/plugin/Play/A.cpp": call, "Code/adapters/A.cpp": call, "Code/tests/Old.cpp": call,
                   "Code/hooks/Ok.h": "// if (it->IsOtherPlayer()) use();"}) as root:
            hits = sorted(hit.split(":")[0] for hit in check_copy_flag.mentions(Path(root)))
        self.assertEqual(hits, ["Code/engine/Actor.h", "Code/hooks/New.cpp", "Code/sync/core/A.cpp"])


if __name__ == "__main__":
    unittest.main()
