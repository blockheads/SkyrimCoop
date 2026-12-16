#pragma once
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool CanStartTogether(const ActorFacts& aFirst, const ActorFacts& aSecond);
} // namespace Coop
