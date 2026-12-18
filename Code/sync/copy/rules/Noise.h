#pragma once
#include <copy/CopyTypes.h>

namespace Coop
{
// Character::UpdateAI (37347) counts the noise down each frame. A copy does not run it.
[[nodiscard]] ActionNoise CountDownNoise(ActionNoise aNoise, float aSeconds);
[[nodiscard]] CopyUpkeep KeepCopy(CopyVitality aSeen, ActionNoise aNoise, float aSeconds);
} // namespace Coop
