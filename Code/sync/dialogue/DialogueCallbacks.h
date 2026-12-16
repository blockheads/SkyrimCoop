#pragma once
#include <Values/Conversation.h>

namespace Coop
{
// A callback can outlive its installation. A pinned input can only post to its original world.
struct DialogueCallbacks
{
    virtual ~DialogueCallbacks() = default;
    [[nodiscard]] virtual bool CanAct() const noexcept = 0;
    [[nodiscard]] virtual uint64_t JudgementRevision() const = 0;
    virtual void Vote(DialogueVote aVote) = 0;
    virtual void Speech(NpcSpeech aSpeech) = 0;
};
} // namespace Coop
