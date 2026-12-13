#pragma once
#include <dialogue/DialogueTypes.h>
#include <span>

namespace Coop
{
enum class VoteResult : uint8_t
{
    Ignore,
    Busy,
    Restore,
    Private,
    Start,
    Join,
    Leave,
    Highlight,
    Pick,
    Skip
};

struct VoteDecision
{
    VoteResult result{};
    std::optional<DialogueLine> line;
};

[[nodiscard]] bool InterruptsMenus(const Conversation& aCurrent, const DialogueRequest& aRequest, PlayerId aHost,
                                   bool aValidSpeaker);
[[nodiscard]] bool Participating(const Conversation& aCurrent, PlayerId aPlayer);
[[nodiscard]] PlayerId AnswerTo(std::span<const Talker> aParty, const Conversation& aCurrent, PlayerId aHost);
[[nodiscard]] VoteDecision DecideVote(const Conversation& aCurrent, std::span<const JudgedRow> aRows,
                                      const DialogueRequest& aRequest, std::span<const Talker> aParty,
                                      PlayerId aHost, bool aSpeakerAlive, bool aCanSkip);
[[nodiscard]] bool OfferLines(const DialogueReading& aReading);
[[nodiscard]] LineCause CauseOf(const Conversation& aCurrent, std::span<const Talker> aParty,
                                const DialogueLine& aLine = {});
} // namespace Coop
