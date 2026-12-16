#pragma once
#include <dialogue/DialogueTypes.h>

namespace Coop
{
enum class MenuStep : uint8_t
{
    Hide,
    Interrupt,
    Dismiss,
    Suspend,
    Open,
    List,
    Answer,
    Listen,
    Wait
};

struct DialogueMenuState
{
    ActionId opened{}, interrupted{};
    DialogueTurn drawn{};
    std::vector<DialogueRow> rows;
    bool restore{}, pending{};
    std::optional<uint32_t> selected, shared, pendingRow;
    CursorPosition cursor;
    uint32_t followed{}, quiet{};
    uint32_t waiting{};
};

[[nodiscard]] MenuStep DecideMenu(const DialogueMenuState& aMenu, const Conversation& aCurrent,
                                  const DialogueScreen& aScreen, PlayerId aLocal);
enum class HighlightStep : uint8_t
{
    Ignore,
    Share,
    Follow
};
[[nodiscard]] HighlightStep DecideHighlight(const DialogueMenuState& aMenu, const Conversation& aCurrent,
                                            const DialogueScreen& aScreen);
[[nodiscard]] DialogueVote MakeVote(const Conversation& aCurrent, ActorLife aLocal, DialogueAction aAction,
                                    uint32_t aRow = 0);

struct DialogueDeparture
{
    bool leave{}, hide{};
};
struct DialogueRevision
{
    bool accept{}, clearSubtitle{}, clearHighlight{};
};
enum class SubtitleStep : uint8_t { Ignore, Keep, Clear, Save };
struct DialogueWait
{
    uint32_t waiting{};
    bool pending{}, retry{}, warn{}, acceptDrawing{};
};
enum class DialogueFrame : uint8_t { Reset, Leave, Hide, Update };
[[nodiscard]] DialogueDeparture DepartingTalker(const Conversation& aCurrent, PlayerId aPlayer, ActionId aLeaving,
                                                  ActionId aOpened);
[[nodiscard]] DialogueRevision NoticeTurn(const ConversationUpdate& aUpdate, ActionId aRevision,
                                           const DialogueTurn& aTurn, std::optional<uint32_t> aPendingRow);
[[nodiscard]] SubtitleStep NoticeSpeech(const NpcSpeech& aSpeech, const Conversation& aCurrent);
[[nodiscard]] DialogueWait WaitForMenu(const DialogueMenuState& aMenu, const Conversation& aCurrent,
                                        const DialogueScreen& aScreen, MenuStep aStep);
[[nodiscard]] bool RefillChoices(const DialogueMenuState& aMenu, const Conversation& aCurrent);
[[nodiscard]] bool ReplaySubtitle(DialogueTurn aDrawn, const std::optional<NpcSpeech>& aSubtitle,
                                   std::span<const NpcSpeech> aQueued);
[[nodiscard]] DialogueFrame PresentDialogue(const Conversation& aCurrent, PlayerId aLocal, ActionId aLeaving,
                                             ActionId aOpened);
[[nodiscard]] bool FollowDrawing(ActionId aOpened, DialogueTurn aPrevious, DialogueTurn aDrawn);
} // namespace Coop
