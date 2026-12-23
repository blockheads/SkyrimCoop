#pragma once
#include <Values/ActorMotion.h>
#include <movement/MovementTypes.h>
#include <optional>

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

// How far the owner went since aLast, for a copy that walks with it. None: the copy goes straight to its goal.
[[nodiscard]] std::optional<LocalStep> OwnersAdvance(const Location& aLast, const Location& aSeen,
                                                     const Location& aGoal);

[[nodiscard]] Correction CorrectPath(const Location& aShown, const Location& aPath, uint64_t aTick);
[[nodiscard]] Location FollowPath(Location aTarget, const Correction& aOffset, uint64_t aTick);
[[nodiscard]] bool FinishesPath(const MotionState& aBefore, const MotionState& aAfter);
} // namespace Coop
