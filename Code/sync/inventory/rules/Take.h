#pragma once
#include <inventory/InventoryTypes.h>
#include <variant>

namespace Coop
{
[[nodiscard]] GripStep ResolveGrip(PlayerId aHere, const LooseItem* apOld, const LooseItem& aItem,
                                   const Attempt* apAttempt);
enum class HandStep : uint8_t
{
    Claim,
    Release,
    Wait
};
[[nodiscard]] HandStep DecideHand(PlayerId aHere, const LooseItem* apItem, bool aPending);
[[nodiscard]] bool ConsumeFailedHold(bool aAttemptedBefore, bool aAttemptedNow, bool aPending, bool aPlaced);
[[nodiscard]] bool RefusedPress(const Attempt* apAttempt, const Unavailable& aReason);
[[nodiscard]] FollowUp AfterClear(ClearStep aAttempted, ClearStep aNext);
[[nodiscard]] bool CanSeed(const Taker& aTaker, const Bag& aBag);
[[nodiscard]] bool Eligible(const Taker* apPlayer, ActorLife aActor);
[[nodiscard]] std::optional<Reason> RefuseTap(const Taker* apPlayer, const LooseItem* apKnown, const Take& aTap);
[[nodiscard]] std::variant<Taken, Reason> DecideTake(const Taker* apPlayer, const LooseItem* apItem, const Take& aTap,
                                                     int32_t aCount);
enum class RollStep : uint8_t
{
    Reject,
    Wait,
    Match,
    Take
};
[[nodiscard]] RollStep DecideRoll(SubjectId aObject, const RollCorrection& aRoll, const LocalObject& aLocal,
                                  ActorLife aActor);
[[nodiscard]] std::optional<LooseItem> ResolvePlaced(SubjectId aObject, const LooseItem* apKnown,
                                                     std::optional<LooseItem> aSeen);
[[nodiscard]] bool FreshPress(const Taker* apPlayer, const HostHand& aHand, const Grab& aGrab);
[[nodiscard]] std::optional<Reason> RefuseGrab(const HostHand& aHand, const LooseItem* apKnown,
                                               const LooseItem* apSeen);
[[nodiscard]] std::optional<Pose> NextSample(const LooseItem* apItem, PlayerId aHere, Pose aPosition,
                                             const std::optional<Pose>& aLast, uint64_t aElapsedMs = 0);
[[nodiscard]] bool AcceptPose(const LooseItem* apItem, PlayerId aWriter, const Pose& aPose);
[[nodiscard]] std::optional<Pose> DecideRelease(const Taker* apPlayer, const LooseItem* apItem, PlayerId aSender,
                                                const Release& aRelease);
[[nodiscard]] Receipt DecideReceipt(PlayerId aHere, const LooseItem* apKnown, const Taken& aTaken);
[[nodiscard]] PickupStep DecidePickup(const Quantity& aStack, const LocalObject& aSeen, int32_t aHeld);
[[nodiscard]] ClearStep DecideClear(SubjectId aId, const LocalObject& aSeen, std::optional<NativeGrip> aHand,
                                    std::optional<NativeGrip> aRefused = {});
[[nodiscard]] Placement AfterPlacement(BodyAccess aResult);
} // namespace Coop
