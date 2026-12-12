#pragma once
#include <combat/CombatTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] HitRoute JudgeHit(CombatSide aAttacker, CombatSide aVictim, bool aTogether);
[[nodiscard]] bool AcceptStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast, const ActorFacts& aAttacker,
                                const ActorFacts& aVictim);
[[nodiscard]] bool Retaliate(FriendlyHits& aHits, uint64_t aNow, int32_t aAllowed);
} // namespace Coop
