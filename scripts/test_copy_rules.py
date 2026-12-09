"""The two copy folders' checks (docs/design/ownership.md): rule 1's count and rule 2's names."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_copy_flag  # noqa: E402
import check_layout  # noqa: E402


def tree(files):
    directory = tempfile.TemporaryDirectory()
    for name, text in files.items():
        path = Path(directory.name) / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    return directory


class SameName(unittest.TestCase):
    def test_a_decision_with_no_file_that_does_it_is_found(self):
        with tree({"sync/copy/AiState.h": "", "sync/copy/Hits.h": "", "sync/copy/hits_tests.cpp": "",
                   "hooks/Copy/AiState.cpp": "", "hooks/Copy/Perks.cpp": ""}) as code:
            self.assertEqual(check_layout.undone_decisions(Path(code)), ["Hits"])

    def test_a_folder_is_one_topic_named_by_the_folder(self):
        with tree({"sync/copy/HandOver/HostClaims.cpp": "", "sync/copy/HandOver/Lease.h": "",
                   "sync/copy/KillMoves/KillMoves.h": "", "hooks/Copy/HandOver.cpp": ""}) as code:
            self.assertEqual(check_layout.undone_decisions(Path(code)), ["KillMoves"])

    def test_an_engine_only_topic_and_a_test_are_fine(self):
        with tree({"sync/copy/AiState.h": "", "sync/copy/ai_state_tests.cpp": "", "hooks/Copy/AiState.cpp": "",
                   "hooks/Copy/Perks.cpp": ""}) as code:
            self.assertEqual(check_layout.undone_decisions(Path(code)), [])


class FeaturesNeverMentionCopies(unittest.TestCase):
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
