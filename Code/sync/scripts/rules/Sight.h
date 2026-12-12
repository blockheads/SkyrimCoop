#pragma once
#include <party/ActivityTypes.h>
#include <scripts/SpatialTypes.h>

namespace Coop
{
[[nodiscard]] bool CanCheckSight(const SightCheck& aCheck, ActorLife aLocal);
[[nodiscard]] bool AcceptSight(PlayerId aSender, const ActorFacts& aPlayer, const SightCheck& aPending,
                               const SightReport& aReply);
[[nodiscard]] bool AskAgain(uint64_t aNow, uint64_t aSent, bool aPending);
} // namespace Coop
