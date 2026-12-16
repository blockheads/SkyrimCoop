#include <algorithm>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Pickup.h>

#include <inventory/rules/Drops.h>
namespace Coop
{
HandStep DecideHand(PlayerId aHere, const LooseItem* apItem, bool aPending)
{
    if (apItem && (!apItem->present || (apItem->grip && apItem->grip->writer != aHere)))
        return HandStep::Release;
    if (aPending || (apItem && apItem->grip))
        return HandStep::Wait;
    return HandStep::Claim;
}

bool ConsumeFailedHold(bool aAttemptedBefore, bool aAttemptedNow, bool aPending, bool aPlaced)
{
    // Skyrim tries a hold once. Its pending activation would otherwise run on release if the grab failed.
    return !aAttemptedBefore && aAttemptedNow && aPending && aPlaced;
}

bool FreshPress(const Taker* apPlayer, const HostHand& aHand, const Grab& aGrab)
{
    // A refused press is still consumed. Another life cannot advance this hand's counter.
    return apPlayer && apPlayer->body == aGrab.actor && aGrab.object != SubjectId{} && aGrab.press > aHand.lastPress;
}

std::optional<Reason> RefuseGrab(const Taker& aPlayer, const HostHand& aHand, const LooseItem* apKnown, bool aDragging)
{
    if (!aPlayer.alive || aPlayer.controlsLocked)
        return Reason::Ineligible;
    if (apKnown && !apKnown->present)
        return Reason::Gone;
    if (aDragging || (apKnown && apKnown->grip) || aHand.holding != SubjectId{})
        return Reason::Held;
    return {};
}

namespace
{
bool OwnsGrip(const LooseItem* apItem, PlayerId aWriter, const Pose& aPose)
{
    return apItem && apItem->present && apItem->object == aPose.object && apItem->grip == Grip{aWriter, aPose.action};
}

} // namespace

std::optional<Pose> NextSample(const LooseItem* apItem, PlayerId aHere, Pose aPosition,
                               const std::optional<Pose>& aLast, uint64_t aElapsedMs)
{
    if (!apItem || !apItem->grip || apItem->grip->writer != aHere)
        return {};
    aPosition.action = apItem->grip->action;
    aPosition.tick = apItem->pose.tick;
    if (aLast && aLast->object == aPosition.object && aLast->action == aPosition.action)
    {
        // Motion is unreliable. Refresh even a motionless hand so one loss cannot strand the cup.
        constexpr uint64_t kRefreshMs = 250;
        if (aElapsedMs < kRefreshMs && aLast->x == aPosition.x && aLast->y == aPosition.y && aLast->z == aPosition.z &&
            aLast->rotation == aPosition.rotation)
            return {};
        aPosition.tick = std::max(aPosition.tick, aLast->tick);
    }
    ++aPosition.tick;
    if (!AcceptPose(apItem, aHere, aPosition))
        return {};
    return aPosition;
}

bool AcceptPose(const LooseItem* apItem, PlayerId aWriter, const Pose& aPose)
{
    return OwnsGrip(apItem, aWriter, aPose) && aPose.tick > apItem->pose.tick && aPose.WellFormed();
}

std::optional<Pose> DecideRelease(const Taker* apPlayer, const LooseItem* apItem, PlayerId aSender,
                                  const Release& aRelease)
{
    const auto& rest = aRelease.rest;
    if (!Eligible(apPlayer, aRelease.actor) || !OwnsGrip(apItem, aSender, rest))
        return {};
    // A newer sample can overtake a reliable release. Keep its position and still free the object.
    return rest.tick >= apItem->pose.tick && rest.WellFormed() ? rest : apItem->pose;
}

HandChange ObserveGrip(std::optional<NativeGrip> aPrevious, std::optional<NativeGrip> aCurrent)
{
    if (aPrevious == aCurrent)
        return {.sample = aCurrent.has_value()};
    return {.release = aPrevious.has_value(), .claim = aCurrent.has_value()};
}

HandRest ReleasePose(SubjectId aId, const LooseItem* apItem, PlayerId aHere, bool aPending,
                     const std::optional<Pose>& aPosition, const std::optional<Pose>& aLast)
{
    if (apItem && apItem->grip && apItem->grip->writer == aHere)
    {
        const auto rest = aPosition ? NextSample(apItem, aHere, *aPosition, aLast) : std::nullopt;
        return {.send = rest.value_or(aLast.value_or(apItem->pose))};
    }
    if (!aPending)
        return {};
    auto rest = aPosition.value_or(apItem ? apItem->pose : Pose{aId});
    rest.tick = aPosition ? 1 : 0;
    return {.pending = rest};
}

bool NewerHandPose(const LooseItem* apItem, PlayerId aHere, const Pose& aPose, const Pose* apLast)
{
    return AcceptPose(apItem, aHere, aPose) && (!apLast || aPose.tick > apLast->tick);
}

HandPoseStep ReceiveHandPose(const LooseItem* apItem, PlayerId aHere, const Pose& aPose)
{
    if (!apItem || !apItem->grip || !AcceptPose(apItem, apItem->grip->writer, aPose))
        return HandPoseStep::Ignore;
    return apItem->grip->writer == aHere ? HandPoseStep::Remember : HandPoseStep::Place;
}

bool SupersedesHand(const LooseItem* apItem, ActionId aAction)
{
    return apItem && !apItem->grip && apItem->pose.action < aAction;
}

bool ExpiredHand(const HostHand& aHand, uint64_t aNow)
{
    return aHand.holding != SubjectId{} && aNow > aHand.heard && aNow - aHand.heard > 2000;
}

GripEnd EndGrip(const LooseItem& aItem, bool aImage, bool aReleased)
{
    return {UnplacedPose(aItem, aImage), !aReleased};
}

GrabDecision BeginGrab(const Taker* apPlayer, const HostHand* apHand, const Grab& aGrab,
                       const LooseItem* apKnown, bool aDragging, bool aPending)
{
    if (!apHand || !FreshPress(apPlayer, *apHand, aGrab))
        return {false, Reason::Ineligible};
    if (const auto reason = RefuseGrab(*apPlayer, *apHand, apKnown, aDragging))
        return {true, reason};
    return {true, aPending ? std::optional{Reason::Held} : std::nullopt};
}

std::optional<Reason> CheckGrab(const std::optional<LooseItem>& aItem)
{
    return aItem ? std::nullopt : std::optional{Reason::Gone};
}
} // namespace Coop
