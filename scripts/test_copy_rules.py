"""Copy simulation checks. Port coverage is tested with the other layer rules."""
import contextlib
import io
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


class FeaturesNeverMentionCopies(unittest.TestCase):
    def test_legacy_headroom_cannot_hide_a_sync_side_check(self):
        line = "if (actor.IsCopy()) return;\n"
        with tree({"Code/hooks/Old.cpp": line, "Code/sync/core/Proof.h": line,
                   "Code/sync/copy/Actor.cpp": line}) as root:
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(check_copy_flag.main(Path(root)), 0)
                rule = Path(root) / "Code/sync/inventory/rules/Take.cpp"
                rule.parent.mkdir(parents=True)
                rule.write_text(line)
                self.assertEqual(check_copy_flag.main(Path(root)), 1)

    def test_a_feature_naming_a_side_is_counted_and_the_copy_places_are_not(self):
        line = "if (m_bridge.Copy(aFormId)) Use(CopyActor{}); // a CopyRef in a comment\n"
        with tree({"Code/sync/combat/A.cpp": line, "Code/sync/copy/B.h": line, "Code/sync/core/C.cpp": line,
                   "Code/hooks/Copy/D.cpp": line, "Code/hooks/Hooks/Sides.h": line, "Code/engine/E.cpp": line,
                   "Code/sync/combat/a_tests.cpp": line, "Code/tests/F.cpp": line}) as root:
            found = list(check_copy_flag.mentions(Path(root)))
        self.assertEqual(sorted(hit.split(":")[0] for hit in found),
                         ["Code/engine/E.cpp"] * 2 + ["Code/sync/combat/A.cpp"] * 2)


if __name__ == "__main__":
    unittest.main()
