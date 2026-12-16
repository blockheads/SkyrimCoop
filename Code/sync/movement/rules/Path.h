#pragma once
#include <Values/ActorMotion.h>

namespace Coop
{
// The difference between an already displayed guess and the path a late point now describes.
struct Correction
{
    uint64_t start{};
    uint64_t duration{};
    float x{}, y{}, z{}, yaw{}, pitch{};
};

[[nodiscard]] Correction CorrectPath(const Location& aShown, const Location& aPath, uint64_t aTick);
[[nodiscard]] Location FollowPath(Location aTarget, const Correction& aOffset, uint64_t aTick);
[[nodiscard]] bool FinishesPath(const MotionState& aBefore, const MotionState& aAfter);
} // namespace Coop
