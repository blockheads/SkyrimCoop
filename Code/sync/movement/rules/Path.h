#pragma once
#include <movement/MovementTypes.h>

namespace Coop
{
[[nodiscard]] Correction CorrectPath(const Location& aShown, const Location& aPath, uint64_t aTick);
[[nodiscard]] Location FollowPath(Location aTarget, const Correction& aOffset, uint64_t aTick);
[[nodiscard]] bool FinishesPath(const MotionState& aBefore, const MotionState& aAfter);
} // namespace Coop
