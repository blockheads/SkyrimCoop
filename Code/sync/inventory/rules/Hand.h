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

struct HandChange
{
    bool sample{}, release{}, claim{};
};
struct HandRest
{
    std::optional<Pose> send, pending;
};
enum class HandPoseStep : uint8_t
{
    Ignore,
    Remember,
    Place
};
struct GripEnd
{
    bool savePose{}, newAction{};
};
struct GrabDecision
{
    bool consume{};
    std::optional<Reason> refusal;
};

[[nodiscard]] HandChange ObserveGrip(std::optional<NativeGrip> aPrevious, std::optional<NativeGrip> aCurrent);
[[nodiscard]] HandRest ReleasePose(SubjectId aId, const LooseItem* apItem, PlayerId aHere, bool aPending,
                                   const std::optional<Pose>& aPosition, const std::optional<Pose>& aLast);
[[nodiscard]] bool NewerHandPose(const LooseItem* apItem, PlayerId aHere, const Pose& aPose, const Pose* apLast);
[[nodiscard]] HandPoseStep ReceiveHandPose(const LooseItem* apItem, PlayerId aHere, const Pose& aPose);
[[nodiscard]] bool SupersedesHand(const LooseItem* apItem, ActionId aAction);
[[nodiscard]] bool ExpiredHand(const HostHand& aHand, uint64_t aNow);
[[nodiscard]] GripEnd EndGrip(const LooseItem& aItem, bool aImage, bool aReleased);
[[nodiscard]] GrabDecision BeginGrab(const Taker* apPlayer, const HostHand* apHand, const Grab& aGrab,
                                     const LooseItem* apKnown, bool aDragging, bool aPending);
[[nodiscard]] std::optional<Reason> CheckGrab(const std::optional<LooseItem>& aItem);
} // namespace Coop
