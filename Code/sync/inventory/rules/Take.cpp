#include <algorithm>
#include <inventory/rules/Take.h>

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

FollowUp AfterClear(ClearStep aAttempted, ClearStep aNext)
{
    if (aNext == ClearStep::Done)
        return FollowUp::Done;
    // A changed grip has no reference-load wakeup. Sample the hand again on the next frame.
    if (aNext == ClearStep::Release)
        return FollowUp::Next;
    if (aAttempted == aNext || aNext == ClearStep::Wait)
        return FollowUp::Wait;
    return FollowUp::Next;
}

bool CanSeed(const Taker& aTaker, const Bag& aBag)
{
    return aTaker.body.actor != SubjectId{} && aTaker.body.life != LifeId{} &&
           std::ranges::all_of(aBag, [](const auto& aRow) { return aRow.first.WellFormed() && aRow.second >= 0; });
}

bool Eligible(const Taker* apPlayer, ActorLife aActor)
{
    return apPlayer && apPlayer->body == aActor && apPlayer->alive && !apPlayer->controlsLocked;
}

std::optional<Reason> RefuseTap(const Taker* apPlayer, const LooseItem* apKnown, const Take& aTap)
{
    if (!Eligible(apPlayer, aTap.actor))
        return Reason::Ineligible;
    if (aTap.object == SubjectId{} || (apKnown && (!apKnown->present || apKnown->object != aTap.object)))
        return Reason::Gone;
    return {};
}

std::variant<Taken, Reason> DecideTake(const Taker* apPlayer, const LooseItem* apItem, const Take& aTap, int32_t aCount)
{
    if (auto reason = RefuseTap(apPlayer, apItem, aTap))
        return *reason;
    if (!apItem || !apItem->item.WellFormed() || apItem->count <= 0)
        return Reason::Gone;
    if (aTap.seen != Quantity{apItem->item, apItem->count})
        return Reason::DifferentStack;
    if (aCount > INT32_MAX - apItem->count)
        return Reason::Overflow;
    return Taken{apItem->object, apItem->grip, {}, {apItem->item, apItem->count}, aTap.theft};
}

RollStep DecideRoll(SubjectId aObject, const RollCorrection& aRoll, const LocalObject& aLocal, ActorLife aActor)
{
    if (aRoll.actor != aActor || aRoll.previous == aRoll.expected.item.base || !aRoll.expected.item.WellFormed())
        return RollStep::Reject;
    if (!aLocal.inWorld)
        return RollStep::Wait;
    if (!*aLocal.inWorld || aLocal.held == aObject || !aLocal.stack)
        return RollStep::Reject;
    if (*aLocal.stack == aRoll.expected)
        return RollStep::Take;
    if (!aLocal.leveled || aLocal.stack->item.base != aRoll.previous || aLocal.stack->item.HasBinding() ||
        aRoll.expected.item.HasBinding())
        return RollStep::Reject;
    // A different count, owner or extra list is not explained by the base roll.
    auto picked = *aLocal.stack;
    picked.item.base = aRoll.expected.item.base;
    return picked == aRoll.expected ? RollStep::Match : RollStep::Reject;
}

std::optional<LooseItem> ResolvePlaced(SubjectId aObject, const LooseItem* apKnown, std::optional<LooseItem> aSeen)
{
    // A native read cannot resurrect a retired object. A registration alone cannot prove it still exists.
    if (aObject == SubjectId{} || !aSeen || !aSeen->present || aSeen->object != aObject || !aSeen->item.WellFormed() ||
        aSeen->count <= 0 || (apKnown && (!apKnown->present || apKnown->object != aObject)))
        return {};
    if (apKnown && apKnown->drop)
    {
        if (aSeen->item != apKnown->item || aSeen->count != apKnown->count)
            return {};
        aSeen->drop = apKnown->drop;
    }
    aSeen->grip = apKnown ? apKnown->grip : std::nullopt;
    aSeen->pose = apKnown ? apKnown->pose : Pose{aObject};
    return aSeen;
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

Receipt DecideReceipt(PlayerId aHere, const LooseItem* apKnown, const Taken& aTaken)
{
    if ((apKnown && !apKnown->present) || aTaken.object == SubjectId{} || aTaken.winner == PlayerId{} ||
        aTaken.stack.count <= 0 || !aTaken.stack.item.WellFormed())
        return Receipt::Ignore;
    if (aTaken.stack.item.HasBinding())
        return Receipt::Shared;
    return aTaken.winner == aHere ? Receipt::Collect : Receipt::Remove;
}

PickupStep DecidePickup(const Quantity& aStack, const LocalObject& aSeen, int32_t aHeld)
{
    // 40533 itself accepts a deleted reference. A different live list cannot satisfy this grant either.
    if (!aSeen.inWorld)
        return PickupStep::Wait;
    if (!*aSeen.inWorld || aSeen.stack != aStack || aStack.count <= 0)
        return PickupStep::Reject;
    if (aHeld < 0 || aHeld > INT32_MAX - aStack.count)
        return PickupStep::Reject;
    return PickupStep::Collect;
}

ClearStep DecideClear(SubjectId aId, const LocalObject& aSeen, std::optional<NativeGrip> aHand,
                      std::optional<NativeGrip> aRefused)
{
    // A refused press cannot clear a later one. A taken item must leave every hand.
    if (aRefused && aHand != aRefused)
        return ClearStep::Done;
    if (aSeen.held == aId)
        return aHand && aHand->object == aId ? ClearStep::Release : ClearStep::WatchGrip;
    if (aRefused)
        return ClearStep::Done;
    if (!aSeen.inWorld)
        return ClearStep::Wait;
    // An ordinary tombstone must never delete a newly bound reference.
    if (aSeen.stack && aSeen.stack->item.HasBinding())
        return ClearStep::Done;
    return *aSeen.inWorld ? ClearStep::Remove : ClearStep::Done;
}

Placement AfterPlacement(BodyAccess aResult)
{
    if (aResult == BodyAccess::Busy)
        return Placement::Pending;
    if (aResult == BodyAccess::Unloaded)
        return Placement::Unloaded;
    return Placement::None;
}
} // namespace Coop
