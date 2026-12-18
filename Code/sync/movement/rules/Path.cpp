#include <cmath>
#include <core/rules/Location.h>
#include <movement/rules/Motion.h>
#include <movement/rules/Path.h>
#include <numbers>

namespace Coop
{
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
