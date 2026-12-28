#pragma once
#include <cstdint>
#include <physics/BodyGroupTypes.h>
#include <physics/BodyTypes.h>

namespace Coop
{
// How long after a rest a placed body is still put to sleep or placed again.
inline constexpr uint64_t kSettleMs = 2000;
// A body read back this near a rest was put there (the wire carries the rest's floats).
inline constexpr float kExactDistance = 0.01f;
inline constexpr float kExactAngle = 0.001f;
[[nodiscard]] bool SamePose(const BodySample& aLeft, const BodySample& aRight, float aDistance = 0.5f,
                            float aAngle = 0.01f);
[[nodiscard]] bool QuietBody(const BodySample& aAnchor, const BodySample& aNow);
[[nodiscard]] bool SendBody(const BodySample& aLast, const BodySample& aNow);
[[nodiscard]] BodySample BodyAt(const BodySample& aFirst, const BodySample& aNext, uint64_t aTick);
// A still body stays still until it moves: the point to play one frame before a moving sample that follows a still one
// by more than a send interval (a keepalive), so the first step is not spread over the gap.
[[nodiscard]] std::optional<BodySample> HoldStill(const BodySample& aLast, const BodySample& aNext);
// A moving body is heard of several times a second, unless its viewer was far (NearBody) or its game stood still.
[[nodiscard]] bool BackInRange(const BodySample& aLast, const BodySample& aNext);
// A still copy waits where it is for a moving track's first point to be due, instead of creeping there early.
[[nodiscard]] bool AwaitFirstPoint(const BodySample& aSeen, bool aResting, uint64_t aFirst, uint64_t aTick);
[[nodiscard]] KnockStep ReplayKnock(BodyPhase aSeen, BodyPhase aGoal, bool aIssued);
// One loose body (clutter, a skull): no joints, so it can be put exactly on a rest.
[[nodiscard]] bool SingleBody(const BodySample& aSample);
// Joints that pull a group off its pose: a dead ragdoll, a loose group (a container's ragdoll). Never a living actor.
[[nodiscard]] bool JointedGroup(const BodySample& aSample);
// A track in motion: steered along it, placed first when it starts far away.
[[nodiscard]] BodyWrite FollowMotion(const BodyRead& aSeen, const BodySample& aGoal, bool aFirst);
// A track at rest, until a loose body has had its exact place.
[[nodiscard]] BodyWrite FollowRest(const BodyRead& aSeen, const BodySample& aGoal, bool aPlaced, uint64_t aElapsed);
// Slowly leaving its rest: a pose that only holds asleep, in an island something wakes. Not a body a contact holds still
// a little off it, nor one shoved.
[[nodiscard]] bool CreepsOff(const BodySample& aSeen, const BodySample& aGoal);
// A loose body put exactly on its rest: its sleep is tried within the window. Creeping off, it goes back each time and
// the window starts again. Shoved off, it goes back once it lies still, at most kRestCorrections times in that window,
// and past it by a repair (aRepair).
inline constexpr uint8_t kRestCorrections = 2;
[[nodiscard]] BodyWrite KeepRest(const BodyRead& aSeen, const BodySample& aGoal, bool aRepair, uint8_t aCorrections,
                                 uint64_t aElapsed);
// A grip plays the body from its first pose shown here. Until then only the body's own record holds a copy up.
[[nodiscard]] bool PlaysHold(bool aHeld, bool aHeldHere, bool aShown, bool aPlaying) noexcept;
// A copy's ragdoll blends its gap to the owner's flight out over kTakeUpMs, all bodies together: joints tie them.
inline constexpr uint64_t kTakeUpMs = 200;
struct FlightStart
{
    BodySample seen;
    BodySample goal;
    uint64_t at{};
};
[[nodiscard]] BodySample TakeUp(const FlightStart& aStart, const BodySample& aGoal, uint64_t aNow);
[[nodiscard]] std::vector<RigidPose> SteerGroup(const BodySample& aSeen, const BodySample& aGoal, float aFrame);
} // namespace Coop
