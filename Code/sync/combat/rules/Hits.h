#pragma once
#include <combat/CombatTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool FellowRiders(CombatSide aFirst, CombatSide aSecond, uint32_t aFirstMount, uint32_t aSecondMount);
[[nodiscard]] HitRoute JudgeHit(CombatSide aAttacker, CombatSide aVictim, bool aTogether, bool aReflection = false);
[[nodiscard]] bool AcceptStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast, const ActorFacts& aAttacker,
                                const ActorFacts& aVictim, ActionId aRide = {}, ActionId aOtherRide = {});
[[nodiscard]] bool Retaliate(FriendlyHits& aHits, uint64_t aNow, int32_t aAllowed);
} // namespace Coop
