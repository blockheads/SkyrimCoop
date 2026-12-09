"""The dialogue place's wall (docs/design/shared-dialogue-place.md): features never mention the shared conversation."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_dialogue_place  # noqa: E402


def tree(files):
    directory = tempfile.TemporaryDirectory()
    for name, text in files.items():
        path = Path(directory.name) / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    return directory


class FeaturesNeverMentionTheSharedConversation(unittest.TestCase):
    def test_a_feature_naming_the_conversation_is_counted_and_the_place_is_not(self):
        line = 'if (ctx.at<DialogueService>().Bridge().IsMenuOpen()) Send(DialogueCloseRequest{}); // a HostDialogue\n'
        menu = 'if (acEvent.Menu == "Dialogue Menu") Close();\n'
        with tree({"Code/sync/followers/A.cpp": line, "Code/hooks/B.cpp": menu, "Code/sync/dialogue/C.cpp": line,
                   "Code/hooks/Bridges/DialogueBridge.cpp": menu, "Code/sync/game/World.cpp": line,
                   "Code/sync/followers/a_tests.cpp": line, "Code/harness/D.cpp": menu, "Code/tests/E.cpp": line}) as root:
            found = list(check_dialogue_place.mentions(Path(root)))
        self.assertEqual(sorted(hit.split(":")[0] for hit in found),
                         ["Code/hooks/B.cpp"] + ["Code/sync/followers/A.cpp"] * 2)

    def test_the_player_a_script_runs_for_is_not_a_mention(self):
        with tree({"Code/hooks/Crime.cpp": "const uint32_t cPayer = GuestScripts::NativeGuest();\n"}) as root:
            self.assertEqual(list(check_dialogue_place.mentions(Path(root))), [])


if __name__ == "__main__":
    unittest.main()
