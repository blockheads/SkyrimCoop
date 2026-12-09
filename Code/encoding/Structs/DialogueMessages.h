#pragma once

#include <Wire/Message.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/DialogueOption.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

namespace Payloads
{
struct Dialogue
{
    bool operator==(const Dialogue&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, SoundFilename); }

    uint32_t SessionId{};
    std::string SoundFilename;
};

struct Subtitle
{
    bool operator==(const Subtitle&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, Text, TopicFormId, Force); }

    uint32_t SessionId{};
    std::string Text;
    uint32_t TopicFormId{};
    bool Force{}; // shown at any distance (the engine's forceDisplay, as for a line said to the player)
};

// A game's player pressed through the NPC's line: the host's game, which says it, moves on.
struct DialogueSkip
{
    bool operator==(const DialogueSkip&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Conversation, Step); }

    uint32_t Conversation{};
    uint32_t Step{};
};

// The conversation's one highlight (docs/design/shared-dialogue.md): a game's player moved it, every other menu in
// the conversation shows it there. Index: the option's place in the step's merged list.
struct DialogueHighlight
{
    bool operator==(const DialogueHighlight&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Conversation, Step, Index, PlayerId, Seq); }

    uint32_t Conversation{};
    uint32_t Step{};
    uint32_t Index{};
    uint32_t PlayerId{}; // the host's: who moved it
    uint32_t Seq{};      // the mover's count of its moves: its own echo counts only for its latest
};
} // namespace Payloads

struct DialogueRequest final : MessageOf<Payloads::Dialogue, kDialogueRequest> {};
struct NotifyDialogue final : MessageOf<Payloads::Dialogue, kNotifyDialogue> {};
struct SubtitleRequest final : MessageOf<Payloads::Subtitle, kSubtitleRequest> {};
struct NotifySubtitle final : MessageOf<Payloads::Subtitle, kNotifySubtitle> {};
struct DialogueHighlightRequest final : MessageOf<Payloads::DialogueHighlight, kDialogueHighlightRequest> {};
struct NotifyDialogueHighlight final : MessageOf<Payloads::DialogueHighlight, kNotifyDialogueHighlight> {};
struct DialogueSkipRequest final : MessageOf<Payloads::DialogueSkip, kDialogueSkipRequest> {};
struct NotifyDialogueSkip final : MessageOf<Payloads::DialogueSkip, kNotifyDialogueSkip> {};

// Shared dialogue: one conversation for the party, run by the host's game (docs/design/shared-dialogue.md).
// Conversation ids count from 1; steps count picks from 1.

namespace Payloads
{
// A game's player started talking to a copy: the host's game should start it with the real NPC.
struct DialogueStartRequest
{
    uint32_t NpcId{}; // session id
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NpcId); }
    bool operator==(const DialogueStartRequest&) const noexcept = default;
};
} // namespace Payloads
struct DialogueStartRequest final : MessageOf<Payloads::DialogueStartRequest, kDialogueStartRequest> {};

namespace Payloads
{
// The host's game: its player's dialogue menu opened with this NPC (Everyone: the NPC started it, a force greet).
struct DialogueOpened
{
    uint32_t NpcId{};
    bool Everyone{};
    GameId Greeting; // host-selected INFO; copies have no arrest/alarm AI to select it
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NpcId, Everyone, Greeting); }
    bool operator==(const DialogueOpened&) const noexcept = default;
};
} // namespace Payloads
struct DialogueOpenedRequest final : MessageOf<Payloads::DialogueOpened, kDialogueOpenedRequest> {};

namespace Payloads
{
// The host's game showed a step's list: its options in menu order (Choices: a line's choices), and each other
// player's own list for the step (Players), judged for its character.
struct DialogueOptionsRequest
{
    uint32_t Conversation{};
    uint32_t Step{};
    bool Choices{};
    DialogueOptions Options;
    std::vector<PlayerDialogueOptions> Players;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Conversation, Step, Choices, Wire::List(Options, DialogueOption::kMaxOptions), Wire::List(Players, kMaxPartyPlayers));
    }
    bool operator==(const DialogueOptionsRequest&) const noexcept = default;
};
} // namespace Payloads
struct DialogueOptionsRequest final : MessageOf<Payloads::DialogueOptionsRequest, kDialogueOptionsRequest> {};

namespace Payloads
{
// A game's player picked an option of the step's list (its topic and line); Text, as its menu showed it.
struct DialoguePick
{
    uint32_t Conversation{};
    uint32_t Step{};
    GameId Topic;
    GameId Info;
    std::string Text;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Conversation, Step, Topic, Info, Text);
    }
    bool operator==(const DialoguePick&) const noexcept = default;
};
} // namespace Payloads
struct DialoguePickRequest final : MessageOf<Payloads::DialoguePick, kDialoguePickRequest> {};

namespace Payloads
{
// A game's player left the conversation (its menu closed); it ends once nobody is in it. From the host's game
// with Ended: its conversation ended (a goodbye, the NPC walking off), so it ends for everyone.
struct DialogueClose
{
    uint32_t Conversation{};
    bool Ended{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Conversation, Ended); }
    bool operator==(const DialogueClose&) const noexcept = default;
};
} // namespace Payloads
struct DialogueCloseRequest final : MessageOf<Payloads::DialogueClose, kDialogueCloseRequest> {};

namespace Payloads
{
// A game's player joined the conversation (its menu opened on the NPC, or its copy). The player who asked for it
// is in it from the start.
struct DialogueJoin
{
    uint32_t Conversation{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Conversation); }
    bool operator==(const DialogueJoin&) const noexcept = default;
};
} // namespace Payloads
struct DialogueJoinRequest final : MessageOf<Payloads::DialogueJoin, kDialogueJoinRequest> {};

namespace Payloads
{
// The host's game could not start the conversation a guest asked for (its player busy, the engine refused).
struct DialogueStartFailed
{
    uint32_t NpcId{};
    bool NothingToSay{}; // started, and the engine opened nothing: the NPC only says its hello
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NpcId, NothingToSay); }
    bool operator==(const DialogueStartFailed&) const noexcept = default;
};
} // namespace Payloads
struct DialogueStartFailedRequest final : MessageOf<Payloads::DialogueStartFailed, kDialogueStartFailedRequest> {};

namespace Payloads
{
// To the host's game: start its player's conversation with this NPC, for the player who asked.
struct DialogueStart
{
    uint32_t NpcId{};
    uint32_t PlayerId{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NpcId, PlayerId); }
    bool operator==(const DialogueStart&) const noexcept = default;
};
} // namespace Payloads
struct NotifyDialogueStart final : MessageOf<Payloads::DialogueStart, kNotifyDialogueStart> {};

namespace Payloads
{
// A conversation opened: the player who asked opens its menu on its copy, every player when the NPC started it
// (Everyone); others join by talking to it. The host's game learns its id.
struct DialogueOpen
{
    uint32_t Conversation{};
    uint32_t NpcId{};
    bool Everyone{};
    bool InIt{}; // this game is in it (it asked, or the NPC greeted everyone): its menu opens
    GameId Greeting;
    uint32_t Step = 1; // a joiner's: the conversation's step now
    std::string Picked; // while the NPC answers a pick: its text, as the picker's menu showed it
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Conversation, NpcId, Everyone, InIt, Greeting, Step, Picked);
    }
    bool operator==(const DialogueOpen&) const noexcept = default;
};
} // namespace Payloads
struct NotifyDialogueOpen final : MessageOf<Payloads::DialogueOpen, kNotifyDialogueOpen> {};

namespace Payloads
{
// A player's list for a step, judged for its character by the host's engine (Choices: a line's choices).
struct DialogueList
{
    uint32_t Conversation{};
    uint32_t Step{};
    bool Choices{};
    DialogueOptions Options;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Conversation, Step, Choices, Wire::List(Options, DialogueOption::kMaxOptions));
    }
    bool operator==(const DialogueList&) const noexcept = default;
};
} // namespace Payloads
struct NotifyDialogueList final : MessageOf<Payloads::DialogueList, kNotifyDialogueList> {};

namespace Payloads
{
// An option of the step was picked: the host's game says it as if its player had; every other menu waits for the
// next step's list.
struct DialoguePicked
{
    uint32_t Conversation{};
    uint32_t Step{};
    GameId Topic;
    GameId Info;
    uint32_t PlayerId{}; // who pressed it and says it
    std::string Text;  // as the picker's menu showed it: a menu joining mid-line shows it
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Conversation, Step, Topic, Info, PlayerId, Text);
    }
    bool operator==(const DialoguePicked&) const noexcept = default;
};
} // namespace Payloads
struct NotifyDialoguePicked final : MessageOf<Payloads::DialoguePicked, kNotifyDialoguePicked> {};

namespace Payloads
{
// The conversation ended: every game closes its menu, the host's ends its conversation.
struct DialogueClosed
{
    uint32_t Conversation{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Conversation); }
    bool operator==(const DialogueClosed&) const noexcept = default;
};
} // namespace Payloads
struct NotifyDialogueClosed final : MessageOf<Payloads::DialogueClosed, kNotifyDialogueClosed> {};

namespace Payloads
{
// To the host's game: the player the NPC faced left the conversation; it turns to this one.
struct DialogueFace
{
    uint32_t Conversation{};
    uint32_t PlayerId{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Conversation, PlayerId); }
    bool operator==(const DialogueFace&) const noexcept = default;
};
} // namespace Payloads
struct NotifyDialogueFace final : MessageOf<Payloads::DialogueFace, kNotifyDialogueFace> {};

namespace Payloads
{
// The conversation this game asked for will not start.
struct DialogueRefused
{
    uint32_t NpcId{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NpcId); }
    bool operator==(const DialogueRefused&) const noexcept = default;
};
} // namespace Payloads
struct NotifyDialogueRefused final : MessageOf<Payloads::DialogueRefused, kNotifyDialogueRefused> {};

namespace Payloads
{
// To the host: the menu the host's line opened for this game's player closed, or never opened (PickerMenus): the
// reference it was on is free for another player.
struct PickerMenuClosed
{
    ScriptValue Reference; // the call's self, as the host sent it
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Reference); }
    bool operator==(const PickerMenuClosed&) const noexcept = default;
};
} // namespace Payloads
struct PickerMenuClosedRequest final : MessageOf<Payloads::PickerMenuClosed, kPickerMenuClosedRequest> {};
