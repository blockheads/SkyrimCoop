#pragma once
#include <Values/PairedAction.h>
#include <party/ActivityTypes.h>

namespace Coop
{
// The actor's current life is the authority, including when a save restores a dead actor.
[[nodiscard]] inline bool CanEndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit)
{
    return aCurrent.body == aVictim && aCurrent.alive && (!apCredit || apCredit->blow.victim == aVictim);
}
} // namespace Coop
