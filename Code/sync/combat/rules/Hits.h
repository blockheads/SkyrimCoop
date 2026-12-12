#pragma once
#include <combat/CombatTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool FellowRiders(CombatSide aFirst, CombatSide aSecond, uint32_t aFirstMount, uint32_t aSecondMount);
[[nodiscard]] bool AttackCredit(CombatSide aAttacker, CombatSide aVictim);
[[nodiscard]] bool PlayerFinisher(CombatSide aAttacker, CombatSide aVictim, bool aDead);
[[nodiscard]] HitRoute JudgeHit(CombatSide aAttacker, CombatSide aVictim, bool aTogether, bool aReflection = false);
[[nodiscard]] bool AcceptStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast, const ActorFacts& aAttacker,
                                const ActorFacts& aVictim, ActionId aRide = {}, ActionId aOtherRide = {});
[[nodiscard]] HitReaction React(FriendlyHits& aHits, uint64_t aNow, std::optional<int32_t> aAllowed);
} // namespace Coop
