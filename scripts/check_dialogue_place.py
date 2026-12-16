#!/usr/bin/env python3
"""Keep shared conversation state, votes and menu access in dialogue (docs/design/shared-dialogue-place.md).
check_layout.py checks private includes. Also catch public Wire values, callbacks, menu names and access via Game.
The few readers below have specific jobs in the rewrite (docs/design/rewrite.md, forced dialogue).
    scripts/check_dialogue_place.py           # fails on any mention
    scripts/check_dialogue_place.py --list    # every mention
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LAYERS = ("sync", "adapters", "hooks", "engine", "plugin", "encoding", "network", "base", "common", "ui_models")
PLACE = ("sync/dialogue/", "adapters/Dialogue/", "sync/game/")
OWNERS = {
    "hooks/Intercepts/Dialogue.h", "hooks/Intercepts/Dialogue.cpp",
    "engine/Misc/MenuTopicManager.h", "engine/Misc/MenuTopicManager.cpp",
    "encoding/Values/Conversation.h", "encoding/Messages/ConversationMessages.h", "encoding/Opcodes.h",
    "plugin/Play/Runtime.cpp",
}
# Allow a particular name or include, never the whole feature that reads it.
READERS = {
    "engine/Functions/Core.h": {"DialogueItem"},
    "engine/Functions/Misc.h": {"MenuTopicManager.h", "MenuTopicManager", "Dialogue"},
    "encoding/Wire/RequestMessageFactory.h": {"ConversationMessages.h"},
    "encoding/Wire/NotifyMessageFactory.h": {"ConversationMessages.h"},
    # A forced greeting interrupts a participant's open question.
    "sync/scenes/Scenes.h": {"Conversation.h", "const Conversation&"},
    "sync/scenes/Scenes.cpp": {"const Conversation&"},
    "sync/scenes/rules/Screen.h": {"Conversation.h", "const Conversation&"},
    "sync/scenes/rules/Screen.cpp": {"const Conversation&"},
    # Carry the selected line's cause through native dispatch and follower orders.
    "sync/scripts/ScriptTypes.h": {"DialogueTypes.h", "LineCause"},
    "sync/followers/FollowerTypes.h": {"DialogueTypes.h", "LineCause"},
    "adapters/Scripts/Conditions.cpp": {"Conversations.h", "ActiveLine"},
    "adapters/Scripts/Dispatch.cpp": {"Conversations.h", "ActiveLine"},
    "adapters/Scripts/Spatial.cpp": {"Conversations.h", "ActiveLine"},
    "plugin/Play/Followers.h": {"class Conversations", "Native::Conversations"},
    "plugin/Play/Followers.cpp": {"Conversations.h", "Native::Conversations", "ActiveLine"},
}
NAME = (r"Dialogue\w*|HostDialogue|HostConversation|GuestDialogue|IDialogueBridge|MenuTopicManager|"
        r"Conversation(?:s|Update|Messages)?|ActiveLine|LineCause|LineForPlayer|JudgedRow|TalkPress|NpcSpeech|SpeechPart|"
        r"k?(?:Request|Notify)(?:Dialogue|Conversation|NpcSpeech)\w*")
# Read a quoted include as a header, skip ordinary strings and comments, and keep original line numbers.
TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|#\s*include\s*[<"](?P<header>[^>"\n]+)[>"]|'
                   r'(?P<name>"Dialogue Menu"|\bconst\s+Conversation\s*&|\b(?:class\s+Conversations|Native::Conversations|'
                   rf'{NAME})\b)|"(?:\\.|[^"\\\n])*"', re.S)


def references(text):
    for match in TOKEN.finditer(text):
        if match["header"]:
            header = Path(match["header"].replace("\\", "/"))
            if "dialogue" in header.parts or "Dialogue" in header.parts or re.fullmatch(NAME, header.stem):
                yield match.start(), header.name
        elif match["name"]:
            yield match.start(), " ".join(match["name"].split()).replace(" &", "&")


def mentions(root=ROOT):
    code = root / "Code"
    for path in sorted(path for layer in LAYERS for path in (code / layer).rglob("*")):
        relative = path.relative_to(code).as_posix()
        if path.suffix not in (".h", ".hpp", ".cpp") or relative.endswith("_tests.cpp"):
            continue
        if relative.startswith(PLACE) or relative in OWNERS:
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for offset, name in references(text):
            if name not in READERS.get(relative, ()):
                number = text.count("\n", 0, offset) + 1
                yield f"Code/{relative}:{number}: {name}"


def main():
    found = list(mentions())
    if "--list" in sys.argv or found:
        print("\n".join(found))
    print(f"shared-conversation mentions outside the dialogue place: {len(found)} (must be 0)")
    if found:
        print("Use the script cause for attribution. Keep shared conversation decisions in Code/sync/dialogue.",
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
