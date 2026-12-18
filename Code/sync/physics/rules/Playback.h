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
[[nodiscard]] KnockStep ReplayKnock(BodyPhase aSeen, BodyPhase aGoal, bool aIssued);
// One loose body (clutter, a skull): no joints, so it can be put exactly on a rest.
[[nodiscard]] bool SingleBody(const BodySample& aSample);
// Joints that pull a group off its pose: a dead ragdoll, a loose group (a container's ragdoll). Never a living actor.
[[nodiscard]] bool JointedGroup(const BodySample& aSample);
[[nodiscard]] BodyWrite FollowGroup(const BodyRead& aSeen, const BodySample& aGoal, bool aFirst,
                                    bool aRest, bool aPlaced, uint64_t aElapsed,
                                    bool aFinal = false);
[[nodiscard]] std::vector<RigidPose> SteerGroup(const BodySample& aSeen, const BodySample& aGoal, float aFrame);
} // namespace Coop
