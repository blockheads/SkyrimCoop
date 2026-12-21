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
// A still copy waits where it is for a moving track's first point to be due, instead of creeping there early.
[[nodiscard]] bool AwaitFirstPoint(const BodySample& aSeen, bool aResting, uint64_t aFirst, uint64_t aTick);
[[nodiscard]] KnockStep ReplayKnock(BodyPhase aSeen, BodyPhase aGoal, bool aIssued);
// One loose body (clutter, a skull): no joints, so it can be put exactly on a rest.
[[nodiscard]] bool SingleBody(const BodySample& aSample);
// Joints that pull a group off its pose: a dead ragdoll, a loose group (a container's ragdoll). Never a living actor.
[[nodiscard]] bool JointedGroup(const BodySample& aSample);
[[nodiscard]] BodyWrite FollowGroup(const BodyRead& aSeen, const BodySample& aGoal, bool aFirst,
                                    bool aRest, bool aPlaced, uint64_t aElapsed,
                                    bool aFinal = false);
// Whether a grip's hold plays a body now: the holder's own, or another game's from its first pose shown here. Before
// that a copy keeps playing its body's record: nothing else holds it up (pile_carry_release, physics.md).
[[nodiscard]] bool PlaysHold(bool aHeldHere, bool aShown, bool aPlaying) noexcept;
// A single loose body pushed off its exact rest after it was put there (a touching body it woke shoved it): put on the
// rest again once it lies still, within the rest's window (never restarted by this), at most kRestCorrections times a
// rest. Never a held or moving body, never for a rest of another action.
inline constexpr uint8_t kRestCorrections = 2;
[[nodiscard]] bool CorrectRest(const BodyRead& aSeen, const BodySample& aGoal, ActionId aRestAction, uint64_t aElapsed,
                               uint8_t aCorrections);
// A settled single loose body a later push left asleep off its rest (warehouse rocks: past the window CorrectRest no
// longer applies): the settled repair puts it on the rest asleep. Never a held or moving body.
[[nodiscard]] bool RepairRest(const BodyRead& aSeen, const BodySample& aGoal);
// How a copy's ragdoll takes up its owner's flight: where it was and where it should have been when it began is blended
// out over kTakeUpMs. The joints tie the bodies, so they go together (dc4d621a2's RagdollStart).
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
