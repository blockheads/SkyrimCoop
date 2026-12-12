#pragma once
#include <combat/CombatTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool AcceptFight(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor);
[[nodiscard]] GroupStep MatchGroup(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget,
                                   bool aActive);
} // namespace Coop
