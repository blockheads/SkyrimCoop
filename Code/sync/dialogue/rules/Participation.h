#pragma once
#include <Values/Conversation.h>
#include <optional>
#include <party/ActivityTypes.h>
#include <party/rules/Control.h>

namespace Coop
{
[[nodiscard]] inline bool CanTalk(const ActorFacts& aActor, ActorLife aMember)
{
    return aActor.body == aMember && aActor.alive;
}

[[nodiscard]] inline bool DeliverVote(PlayerControl aControl, bool aReady, DialogueAction aAction)
{
    return aReady && aControl.Acting() && (!aControl.fallen || aAction == DialogueAction::Force);
}

struct TalkFrame
{
    bool bind{}, drain{}, present{};
};
[[nodiscard]] inline TalkFrame PlanTalk(bool aPort, bool aPlaying, std::optional<bool> aBound = {})
{
    if (!aPort || !aPlaying)
        return {.drain = true};
    if (!aBound)
        return {.bind = true};
    return {.drain = *aBound, .present = *aBound};
}
} // namespace Coop
