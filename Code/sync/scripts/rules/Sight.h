#pragma once
#include <party/ActivityTypes.h>
#include <scripts/SpatialTypes.h>

namespace Coop
{
[[nodiscard]] bool CanCheckSight(const SightCheck& aCheck, ActorLife aLocal);
[[nodiscard]] bool AcceptSight(PlayerId aSender, const ActorFacts& aPlayer, const SightCheck& aPending,
                               const SightReport& aReply);
[[nodiscard]] bool SightTimedOut(uint64_t aNow, uint64_t aSince);
[[nodiscard]] bool SightIdle(uint64_t aNow, uint64_t aUsed);
[[nodiscard]] bool RenewSight(uint64_t aNow, uint64_t aSent, uint64_t aUsed);
} // namespace Coop
