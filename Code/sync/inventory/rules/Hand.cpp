#include <algorithm>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Pickup.h>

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

std::optional<Reason> RefuseGrab(const Taker& aPlayer, const HostHand& aHand, const LooseItem* apKnown,
                                               bool aDragging)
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
} // namespace Coop
