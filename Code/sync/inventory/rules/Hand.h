#pragma once
#include <inventory/InventoryTypes.h>
#include <span>

namespace Coop
{
enum class HandStep : uint8_t
{
    Claim,
    Release,
    Wait
};
[[nodiscard]] HandStep DecideHand(PlayerId aHere, const LooseItem* apItem, bool aPending);
[[nodiscard]] bool ConsumeFailedHold(bool aAttemptedBefore, bool aAttemptedNow, bool aPending, bool aPlaced);
[[nodiscard]] bool FreshPress(const Taker* apPlayer, const HostHand& aHand, const Grab& aGrab);
[[nodiscard]] std::optional<Reason> RefuseGrab(const Taker& aPlayer, const HostHand& aHand, const LooseItem* apKnown,
                                               bool aDragging = false);
// A held pose's tick is the writer's frame time (aNow), strictly increasing in one grip. A grant starts at 0.
[[nodiscard]] std::optional<Pose> NextSample(const LooseItem* apItem, PlayerId aHere, Pose aPosition,
                                             const std::optional<Pose>& aLast, uint64_t aElapsedMs = 0,
                                             uint64_t aNow = 0);
[[nodiscard]] bool AcceptPose(const LooseItem* apItem, PlayerId aWriter, const Pose& aPose);
// A pose of the hand while its claim waits for the grant, if it moved or a refresh is due.
[[nodiscard]] bool KeepEarly(const EarlyHold& aEarly, const Pose& aPosition, uint64_t aNow);
// Only a refusal of this very press ends its early poses, never an older press on the same item.
[[nodiscard]] bool RefusesEarly(const EarlyHold& aEarly, const Unavailable& aRefusal);
// The hand's last pose again at the previous frame, when it starts to move after a still spell. The copy
// otherwise blends the start of the motion from the last refresh, up to 250 ms before.
[[nodiscard]] std::optional<Pose> StillUntil(std::span<const Pose> aSent, const Pose& aNext, uint64_t aBefore);
// One drain's poses to send: each object's in tick order, once a tick, at most the newest 66 (an early
// hold's 64, its still point and the live one). Acceptance (AcceptPose) is the caller's.
[[nodiscard]] std::vector<Pose> OrderPoses(std::vector<Pose> aMoved);
// The early poses in order under the granted action. Their ticks stay the writer's times.
[[nodiscard]] std::vector<Pose> GrantEarly(const EarlyHold& aEarly, const LooseItem& aGranted);
// The same place and turn, whatever the tick.
[[nodiscard]] bool SamePlace(const Pose& aLeft, const Pose& aRight);
// A release's rest after the last played point. The holder sends every move, so its hand stayed at the last
// point until the frame before the rest.
[[nodiscard]] std::vector<TimedPose> RestPoints(const TimedPose& aLast, const Pose& aRest, uint64_t aAt);
[[nodiscard]] HeldShow ShowHeld(std::span<const TimedPose> aPoints, uint64_t aTick);
[[nodiscard]] HeldEnd EndHeld(const HeldPlay& aPlay, const LooseItem& aItem);
// A released hold's last steps end within the release watch (500 ms), whatever time its writer gave them.
[[nodiscard]] bool TailDone(const HeldPlay& aPlay, bool aShown, uint64_t aNow);
[[nodiscard]] std::optional<Pose> DecideRelease(const Taker* apPlayer, const LooseItem* apItem, PlayerId aSender,
                                                const Release& aRelease);
} // namespace Coop
