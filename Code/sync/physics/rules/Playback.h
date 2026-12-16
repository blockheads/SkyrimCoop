#pragma once
#include <physics/BodyGroupTypes.h>
#include <physics/BodyTypes.h>

namespace Coop
{
[[nodiscard]] bool SamePose(const BodySample& aLeft, const BodySample& aRight, float aDistance = 0.5f,
                            float aAngle = 0.01f);
[[nodiscard]] bool QuietBody(const BodySample& aAnchor, const BodySample& aNow);
[[nodiscard]] bool SendBody(const BodySample& aLast, const BodySample& aNow);
[[nodiscard]] BodySample BodyAt(const BodySample& aFirst, const BodySample& aNext, uint64_t aTick);
[[nodiscard]] KnockStep ReplayKnock(BodyPhase aSeen, BodyPhase aGoal, bool aIssued);
[[nodiscard]] BodyWrite FollowGroup(const BodyRead& aSeen, const BodySample& aGoal, bool aFirst,
                                    bool aRest, bool aPlaced, uint64_t aElapsed);
[[nodiscard]] std::vector<RigidPose> SteerGroup(const BodySample& aSeen, const BodySample& aGoal, float aFrame);
} // namespace Coop
