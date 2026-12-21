#include <algorithm>
#include <cmath>
#include <core/rules/Body.h>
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
                               const std::optional<Pose>& aLast, uint64_t aElapsedMs, uint64_t aNow)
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
    aPosition.tick = std::max(aPosition.tick + 1, aNow);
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

bool KeepEarly(const EarlyHold& aEarly, const Pose& aPosition, uint64_t aNow)
{
    // About a second of frames. A grant still missing then is held up, not a hand in motion.
    constexpr size_t kEarlyPoses = 64;
    constexpr uint64_t kRefreshMs = 250;
    if (!aNow || !aPosition.WellFormed())
        return false;
    if (aEarly.poses.empty())
        return true;
    const auto& last = aEarly.poses.back();
    // A move after a still spell adds two (StillUntil).
    if (aEarly.poses.size() + 2 > kEarlyPoses || aNow <= last.tick)
        return false;
    const bool still =
        last.x == aPosition.x && last.y == aPosition.y && last.z == aPosition.z && last.rotation == aPosition.rotation;
    return !still || aNow - last.tick >= kRefreshMs;
}

bool RefusesEarly(const EarlyHold& aEarly, const Unavailable& aRefusal)
{
    return aEarly.object == aRefusal.object && aEarly.claim == aRefusal.press;
}

std::optional<Pose> StillUntil(std::span<const Pose> aSent, const Pose& aNext, uint64_t aBefore)
{
    if (aSent.empty())
        return {};
    auto last = aSent.back();
    const bool moved = last.x != aNext.x || last.y != aNext.y || last.z != aNext.z || last.rotation != aNext.rotation;
    if (!moved || aBefore <= last.tick)
        return {};
    last.tick = aBefore;
    return last;
}

std::vector<Pose> OrderPoses(std::vector<Pose> aMoved)
{
    constexpr size_t kPerObject = 66;
    std::ranges::sort(aMoved, [](const Pose& aLeft, const Pose& aRight) {
        return std::pair{aLeft.object, aLeft.tick} < std::pair{aRight.object, aRight.tick};
    });
    const auto [first, last] = std::ranges::unique(
        aMoved, [](const Pose& aLeft, const Pose& aRight) { return aLeft.object == aRight.object && aLeft.tick == aRight.tick; });
    aMoved.erase(first, last);
    std::vector<Pose> result;
    for (auto it = aMoved.begin(); it != aMoved.end();)
    {
        const auto end = std::ranges::find_if(it, aMoved.end(), [&](const Pose& aPose) { return aPose.object != it->object; });
        const auto count = static_cast<size_t>(end - it);
        result.insert(result.end(), it + static_cast<std::ptrdiff_t>(count - std::min(count, kPerObject)), end);
        it = end;
    }
    return result;
}

std::vector<Pose> GrantEarly(const EarlyHold& aEarly, const LooseItem& aGranted)
{
    std::vector<Pose> result;
    if (!aGranted.grip || aEarly.object != aGranted.object)
        return result;
    auto tick = aGranted.pose.tick;
    for (auto early : aEarly.poses)
    {
        if (early.tick <= tick)
            continue;
        tick = early.tick;
        early.object = aGranted.object;
        early.action = aGranted.grip->action;
        result.push_back(early);
    }
    return result;
}

bool SamePlace(const Pose& aLeft, const Pose& aRight)
{
    return aLeft.x == aRight.x && aLeft.y == aRight.y && aLeft.z == aRight.z && aLeft.rotation == aRight.rotation;
}

std::vector<TimedPose> RestPoints(const TimedPose& aLast, const Pose& aRest, uint64_t aAt)
{
    const auto at = std::max(aAt, aLast.at + 1);
    if (SamePlace(aLast.pose, aRest) || at - aLast.at < 2)
        return {{aRest, at}};
    auto still = aLast;
    still.at = at - 1;
    return {still, {aRest, at}};
}

HeldShow ShowHeld(std::span<const TimedPose> aPoints, uint64_t aTick)
{
    HeldShow result;
    while (aPoints.size() - result.played >= 2 && aPoints[result.played + 1].at <= aTick)
        ++result.played;
    const auto due = aPoints.subspan(result.played);
    if (due.empty() || due.front().at > aTick)
        return result;
    const auto& from = due.front();
    if (due.size() == 1 || due[1].at <= from.at)
        return {result.played, from.pose};
    const auto& to = due[1];
    const float t = static_cast<float>(aTick - from.at) / static_cast<float>(to.at - from.at);
    auto pose = from.pose;
    pose.x = std::lerp(from.pose.x, to.pose.x, t);
    pose.y = std::lerp(from.pose.y, to.pose.y, t);
    pose.z = std::lerp(from.pose.z, to.pose.z, t);
    pose.rotation = Blend(from.pose.rotation, to.pose.rotation, t);
    return {result.played, pose};
}

bool TailDone(const HeldPlay& aPlay, bool aShown, uint64_t aNow)
{
    // Bodies watches a released item this long (BodyStage::ReleasedAway) before its own samples move it.
    constexpr uint64_t kTailMs = 500;
    if (!aPlay.released)
        return false;
    return (aShown && aPlay.points.size() == 1) || aNow >= aPlay.releasedAt + kTailMs;
}

HeldEnd EndHeld(const HeldPlay& aPlay, const LooseItem& aItem)
{
    if (!aItem.present)
        return HeldEnd::Drop;
    if (aItem.grip == aPlay.grip)
        return HeldEnd::Keep;
    // Only a release of this grip ends in its rest. A new grip starts its own playback.
    const bool rest = !aItem.grip && aItem.pose.action == aPlay.grip.action &&
                      (!aPlay.points.empty() || !aPlay.arrived.empty());
    return rest ? HeldEnd::Rest : HeldEnd::Drop;
}
} // namespace Coop
