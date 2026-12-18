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
    Hold,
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
} // namespace Coop
