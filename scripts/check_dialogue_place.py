#!/usr/bin/env python3
"""A wall at zero (docs/design/shared-dialogue-place.md, "How the gate keeps it"): features never mention the shared
conversation. Everything that exists because a conversation is shared lives in the dialogue place (Code/sync/dialogue
and its bridge, Code/hooks/Bridges/DialogueBridge, the engine's MenuTopicManager), so a feature deals with one ordinary
conversation and reads only "the player a script runs for" (GuestScripts::NativeGuest). Counted, outside the place and
the wiring: the conversation's types, its messages and the dialogue menu's name. Comments, unit tests, the harness and
the tests are not counted.
    scripts/check_dialogue_place.py           # fails on any mention
    scripts/check_dialogue_place.py --list    # every mention
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MENTION = re.compile(r"\b(?:DialogueService|IDialogueBridge|HostDialogue|HostConversation|GuestDialogue|MenuTopicManager|"
                     r"Dialogue\w*Request|NotifyDialogue\w*)\b|\"Dialogue Menu\"")
PLACE = ("sync/dialogue/", "hooks/Bridges/DialogueBridge.", "engine/Misc/MenuTopicManager.", "engine/Functions/",
         "hooks/DialogueCalls.")
# What builds and connects every feature: the role made and dropped, a joiner sent the conversation, the bridge made.
WIRING = ("sync/game/", "sync/core/IEngine.h", "sync/core/World.h", "plugin/SkyrimEngine.")
COMMENT = re.compile(r"//.*")


def counted(relative):
    return (relative.split("/")[0] in ("sync", "hooks", "engine", "plugin") and not relative.endswith("_tests.cpp")
            and not relative.startswith(PLACE + WIRING))


def mentions(root=ROOT):
    code = root / "Code"
    for path in sorted(code.rglob("*")):
        if path.suffix not in (".h", ".cpp") or not counted(path.relative_to(code).as_posix()):
            continue
        for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            for _ in MENTION.finditer(COMMENT.sub("", line)):
                yield f"{path.relative_to(root)}:{number}: {line.strip()}"


def main():
    found = list(mentions())
    if "--list" in sys.argv or found:
        print("\n".join(found))
    print(f"shared-conversation mentions outside the dialogue place: {len(found)} (must be 0)")
    if found:
        print("a feature names the shared conversation: ask for the player a script runs for, or put it in "
              "Code/sync/dialogue", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
