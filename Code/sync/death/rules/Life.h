#pragma once
#include <Values/PairedAction.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] inline bool AcceptFall(PlayerId aSender, const ActorFacts& aActor, ActorLife aBody)
{
    return aActor.player && aActor.owner == aSender && aActor.body == aBody && aActor.alive;
}

// The actor's current life is the authority, including when a save restores a dead actor.
[[nodiscard]] inline bool CanEndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit)
{
    return aCurrent.body == aVictim && aCurrent.alive && (!apCredit || apCredit->blow.victim == aVictim);
}
} // namespace Coop
