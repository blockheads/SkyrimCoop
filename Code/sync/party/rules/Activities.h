#pragma once
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool CanStartTogether(const ActorFacts& aFirst, const ActorFacts& aSecond);
[[nodiscard]] bool CanClaimTogether(const ActorFacts& aFirst, const ActorFacts& aSecond,
                                     std::optional<Claim> aFirstUse, std::optional<Claim> aSecondUse, ActionId aAction);
[[nodiscard]] bool CanClaim(ActionId aAction);
} // namespace Coop
