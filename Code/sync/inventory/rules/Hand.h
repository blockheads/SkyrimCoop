#pragma once
#include <inventory/InventoryTypes.h>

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
[[nodiscard]] std::optional<Pose> NextSample(const LooseItem* apItem, PlayerId aHere, Pose aPosition,
                                             const std::optional<Pose>& aLast, uint64_t aElapsedMs = 0);
[[nodiscard]] bool AcceptPose(const LooseItem* apItem, PlayerId aWriter, const Pose& aPose);
[[nodiscard]] std::optional<Pose> DecideRelease(const Taker* apPlayer, const LooseItem* apItem, PlayerId aSender,
                                                const Release& aRelease);
} // namespace Coop
