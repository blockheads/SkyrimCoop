#pragma once
#include <Values/ActorMotion.h>

namespace Coop
{
// A movement frame follows the engine's unscaled step. Keep session deadlines on the wall clock.
struct MovementFrame
{
    uint64_t now{}, tick{};
    double fraction{};
};

[[nodiscard]] MovementFrame PaceMovement(MovementFrame aLast, uint64_t aNow, float aSeconds);

// The difference between an already displayed guess and the path a late point now describes.
struct Correction
{
    uint64_t start{};
    uint64_t duration{};
    float x{}, y{}, z{}, yaw{}, pitch{};
};

// A grounded controller can miss some of its first step out of a stop, including a turn.
struct GroundStride
{
    Location goal;
    bool still{};
    uint64_t first{};
    float length{};
    Correction recovery{};
    bool shortStep{};
};

[[nodiscard]] GroundStride NextStride(const GroundStride& aLast, const Location& aSeen, const Location& aGoal,
                                      uint64_t aTick);

[[nodiscard]] Correction CorrectPath(const Location& aShown, const Location& aPath, uint64_t aTick);
[[nodiscard]] Location FollowPath(Location aTarget, const Correction& aOffset, uint64_t aTick);
[[nodiscard]] bool FinishesPath(const MotionState& aBefore, const MotionState& aAfter);
} // namespace Coop
