"""Only dialogue owns the shared conversation. A reader may consume its specific input."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_dialogue_place  # noqa: E402


def hits(files):
    with tempfile.TemporaryDirectory() as root:
        for name, text in files.items():
            path = Path(root) / "Code" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        return list(check_dialogue_place.mentions(Path(root)))


class DialoguePlacement(unittest.TestCase):
    def test_the_implementation_wiring_and_test_code_are_outside_the_count(self):
        self.assertEqual(hits({
            "sync/dialogue/HostDialogue.cpp": "Send(NotifyConversation{});",
            "sync/dialogue/rules/Conversation.cpp": "bool Participating(const Conversation& talk);",
            "adapters/Dialogue/Menu.cpp": 'Open("Dialogue Menu");',
            "engine/Misc/MenuTopicManager.cpp": "MenuTopicManager* MenuTopicManager::Get();",
            "engine/Functions/Misc.h": "struct MenuTopicManager;",
            "hooks/Intercepts/Dialogue.h": "struct DialogueCallbacks;",
            "hooks/Intercepts/Dialogue.cpp": "void Hook(MenuTopicManager*);",
            "sync/game/Game.h": "HostDialogue dialogue;",
            "plugin/Play/Runtime.cpp": "Native::Conversations s_dialogue;",
            "encoding/Messages/ConversationMessages.h": "struct RequestDialogueVote;",
            "encoding/Wire/NotifyMessageFactory.h": "#include <Messages/ConversationMessages.h>",
            "encoding/Opcodes.h": "X(NotifyConversation)",
            "sync/followers/a_tests.cpp": "NotifyConversation message;",
            "harness/TestHarness/Play/Inspect.cpp": 'Watch("Dialogue Menu");',
            "tests/games/dialogue.cpp": "game.Conversations().Vote(vote);",
        }), [])

    def test_another_feature_cannot_watch_the_menu_or_reach_through_the_game_or_wire(self):
        found = hits({
            "sync/inventory/Trade.cpp": "game.Conversations().Vote(DialogueVote{});",
            "adapters/Crime/Guards.cpp": 'if (name == "Dialogue Menu") Close();',
            "hooks/Intercepts/Trade.cpp": "MenuTopicManager::Get();",
            "plugin/Play/Trade.cpp": "auto* host = Find<HostDialogue>();",
            "sync/party/Ask.hpp": "RequestDialogueVote request;",
            "sync/followers/Listen.h": '#include "Messages/ConversationMessages.h"',
            "sync/core/Session.cpp": "case kNotifyConversation: return;",
            "encoding/Messages/Trade.h": "ConversationUpdate current;",
        })
        self.assertCountEqual([hit.split(": ")[1] for hit in found], [
            "Conversations", "DialogueVote", '"Dialogue Menu"', "MenuTopicManager", "HostDialogue",
            "RequestDialogueVote", "ConversationMessages.h", "kNotifyConversation", "ConversationUpdate",
        ])

    def test_attribution_and_interruption_do_not_grant_the_rest_of_dialogue(self):
        found = hits({
            "sync/scenes/rules/Screen.cpp": "bool Interrupted(const Conversation& talk); NotifyConversation reply;",
            "sync/scenes/Scenes.h": "#include <Values/Conversation.h>\nvoid Use(const Conversation &); Conversation copy;",
            "sync/scripts/ScriptTypes.h": "#include <dialogue/DialogueTypes.h>\nLineCause line; DialogueRow row;",
            "adapters/Scripts/Dispatch.cpp": '#include "adapters/Dialogue/Conversations.h"\n'
                                             "auto* line = ActiveLine(); MenuTopicManager::Get();",
            "plugin/Play/Followers.h": "class Conversations; void Connect(Native::Conversations& adapter);",
            "plugin/Play/Followers.cpp": "Native::Conversations* adapter; Native::ActiveLine(); game.Conversations();",
            "adapters/Crime/Alarms.cpp": "auto* script = ActiveScript();",
            "sync/inventory/Trade.cpp": "Conversation talk;",
        })
        self.assertCountEqual(found, [
            "Code/sync/scenes/rules/Screen.cpp:1: NotifyConversation",
            "Code/sync/scenes/Scenes.h:2: Conversation",
            "Code/sync/scripts/ScriptTypes.h:2: DialogueRow",
            "Code/adapters/Scripts/Dispatch.cpp:2: MenuTopicManager",
            "Code/plugin/Play/Followers.cpp:1: Conversations",
            "Code/sync/inventory/Trade.cpp:1: Conversation",
        ])

    def test_comments_and_ordinary_strings_do_not_hide_the_next_access(self):
        found = hits({"sync/quests/Story.cpp": '/* DialoguePort\n"Dialogue Menu" */ // HostDialogue\n'
                                               'Log("https://example/Conversation"); NotifyNpcSpeech speech;\n'
                                               'quest.LoadDialogue();'})
        self.assertEqual(found, ["Code/sync/quests/Story.cpp:3: NotifyNpcSpeech"])


if __name__ == "__main__":
    unittest.main()
