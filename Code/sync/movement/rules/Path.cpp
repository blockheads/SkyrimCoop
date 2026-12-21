#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <movement/rules/Motion.h>
#include <movement/rules/Path.h>
#include <numbers>

namespace Coop
{
MovementFrame PaceMovement(MovementFrame aLast, uint64_t aNow, float aSeconds)
{
    if (aNow <= aLast.now)
        return aLast;
    const MovementFrame resume{aNow, std::max(aNow, aLast.tick)};
    if (!aLast.now || aNow - aLast.now > 250 || !(aSeconds > 0.f && aSeconds <= .25f))
        return resume;

    // Skyrim smooths the time used for a stride (68244). A late callback must not stretch that stride
    // then shorten the next. Pay back drift over 16 frames, at most 10% per step, and carry sub-ms time.
    const double step = static_cast<double>(aSeconds) * 1000.;
    const double predicted = step + aLast.fraction;
    const double error = static_cast<double>(aNow) - static_cast<double>(aLast.tick) - predicted;
    // Reset after a hitch before the error can consume the minimum playback delay (AdvanceClock).
    if (std::abs(error) > 60.)
        return resume;
    const double paced = predicted + std::clamp(error / 16., -step * .1, step * .1);
    const auto whole = static_cast<uint64_t>(paced);
    return {aNow, aLast.tick + whole, paced - static_cast<double>(whole)};
}

GroundStride NextStride(const GroundStride& aLast, const Location& aSeen, const Location& aGoal, uint64_t aTick)
{
    if (aSeen.cell != aGoal.cell || !aGoal.grounded || !aGoal.collides || aGoal.lying)
        return {aGoal};
    const float x = aGoal.x - aSeen.x;
    const float y = aGoal.y - aSeen.y;
    if (CopyTranslation(x, y, aGoal.z - aSeen.z, 0) == LocalStep{})
    {
        // A standing copy leaves nearby clutter asleep. A slow walk can cover less than that gap every frame.
        const auto& last = aLast.goal;
        if (last.cell == aGoal.cell && (aGoal.x - last.x) * x + (aGoal.y - last.y) * y > 0.f)
            return {.goal = aGoal, .shortStep = true};
        return {aGoal, true};
    }
    if (aLast.goal.cell != aGoal.cell)
        return {aGoal};
    if (aLast.still)
        return {aGoal, false, aTick, std::hypot(x, y)};

    // A frame with no step can be followed by a short step (20261220-202626, frames 732-733).
    // Recover only the unfinished stride along the path. A shove or a new turn is a different move.
    auto recovery = aLast.recovery;
    if (aLast.first && aTick > aLast.first)
    {
        const float dx = aLast.goal.x - aSeen.x;
        const float dy = aLast.goal.y - aSeen.y;
        const float missing = std::hypot(dx, dy);
        if (missing >= .5f && missing <= aLast.length &&
            dx * (aGoal.x - aLast.goal.x) + dy * (aGoal.y - aLast.goal.y) > 0.f)
            recovery = {aLast.first, 100, -dx, -dy};
    }
    if (!recovery.duration || aTick < recovery.start || aTick - recovery.start >= recovery.duration)
        return {aGoal};
    return {FollowPath(aGoal, recovery, aTick), false, 0, 0, recovery};
}

Correction CorrectPath(const Location& aShown, const Location& aPath, uint64_t aTick)
{
    if (!Adjoins(aShown, aPath) || aShown.lying || aPath.lying || aShown == aPath)
        return {};
    const float dx = aShown.x - aPath.x;
    const float dy = aShown.y - aPath.y;
    const float dz = aShown.z - aPath.z;
    const float angle = std::remainder(aShown.yaw - aPath.yaw, 2.f * std::numbers::pi_v<float>);
    // A missed turn usually costs a few units. A stalled display can have missed several strides.
    const auto distance = std::hypot(dx, dy, dz);
    // Missing a street is a discontinuity. Let the ordinary placement rule land the copy.
    if (distance > 256.f)
        return {};
    const auto duration = distance > 64.f ? 300u : 100u;
    return {aTick, duration, dx, dy, dz, angle, aShown.pitch - aPath.pitch};
}

Location FollowPath(Location aTarget, const Correction& aOffset, uint64_t aTick)
{
    if (aTick < aOffset.start || aTick - aOffset.start >= aOffset.duration)
        return aTarget;
    const float left = 1.f - static_cast<float>(aTick - aOffset.start) / static_cast<float>(aOffset.duration);
    auto place = aTarget;
    place.x += aOffset.x * left;
    place.y += aOffset.y * left;
    place.z += aOffset.z * left;
    place.yaw += aOffset.yaw * left;
    place.pitch += aOffset.pitch * left;
    return ValidLocation(place) ? place : aTarget;
}

bool FinishesPath(const MotionState& aBefore, const MotionState& aAfter)
{
    const auto& last = aBefore.latest;
    const auto& end = aAfter.latest;
    return !aBefore.resting && aAfter.resting && aBefore.writer == aAfter.writer && aBefore.driver == aAfter.driver &&
           last.body == end.body && Adjoins(last.place, end.place) && !last.place.lying && !end.place.lying &&
           end.tick > last.tick;
}
} // namespace Coop
