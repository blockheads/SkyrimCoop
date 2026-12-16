#include <inventory/rules/Objects.h>

#include <inventory/rules/Hand.h>
#include <inventory/rules/Pickup.h>
namespace Coop
{
bool CanPlace(const LooseItem& aItem)
{
    return aItem.object != SubjectId{} && !aItem.grip && aItem.item.WellFormed() && aItem.count > 0;
}

std::optional<ObjectWork> AfterRefusal(const LooseItem* apKnown, const ObjectWork* apWork,
                                       std::optional<NativeGrip> aHand, const Unavailable& aRefusal)
{
    if (apKnown && !apKnown->present)
        return {};
    if (apWork && apWork->claim && apWork->claim->number == aRefusal.press)
    {
        auto next = *apWork;
        next.claim.reset();
        if (aHand && aHand->object == aRefusal.object)
        {
            next.step = ReleaseHand{*aHand};
            next.waiting = false;
        }
        return next;
    }

    // A base change cannot run in a held hand. Never displace a release or wait for another cell load.
    if (aRefusal.reason != Reason::DifferentStack || !aRefusal.roll ||
        (apWork && std::holds_alternative<ReleaseHand>(apWork->step)))
        return {};
    auto next = apWork ? *apWork : ObjectWork{};
    next.step = *aRefusal.roll;
    next.waiting = false;
    return next;
}

std::optional<ObjectUpdate> DecideObject(PlayerId aHere, const LooseItem* apOld, const LooseItem& aItem,
                                         const ObjectWork* apWork)
{
    if ((apOld && !apOld->present) || !aItem.pose.WellFormed() ||
        (aItem.pose.tick && aItem.pose.object != aItem.object))
        return {};
    if (!aItem.present)
        return ObjectUpdate{aItem.item.HasBinding() ? ObjectAction::Keep : ObjectAction::Remove};

    const auto* claim = apWork && apWork->claim ? &*apWork->claim : nullptr;
    if (aItem.grip && aItem.grip->writer == aHere)
    {
        // A hand can open before its grant arrives. Send the final pose under the granted action.
        if (!claim || !claim->released)
            return ObjectUpdate{ObjectAction::Confirm};
        auto rest = *claim->released;
        rest.action = aItem.grip->action;
        return ObjectUpdate{ObjectAction::Confirm, rest};
    }
    const bool wasOurs = apOld && apOld->grip && apOld->grip->writer == aHere;
    if (wasOurs && !claim)
    {
        // A forced drop has a fresh action. The recovering holder can be far
        // from the host's last pose. A voluntary throw keeps its local impulse.
        const bool restore = aItem.pose.tick && aItem.pose.action != apOld->grip->action;
        return ObjectUpdate{ObjectAction::ClearHand, {}, restore ? Placement::Pending : Placement::None};
    }
    if (aItem.pose.tick && (!wasOurs || aItem.grip))
        return ObjectUpdate{ObjectAction::Place};
    return ObjectUpdate{ObjectAction::Keep};
}

std::optional<ActorLife> PendingTap(const ObjectStep& aStep)
{
    if (const auto* tap = std::get_if<AwaitReference>(&aStep))
        return tap->actor;
    if (const auto* roll = std::get_if<RollCorrection>(&aStep))
        return roll->actor;
    return {};
}

bool BlocksSave(const ObjectWork& aWork)
{
    if (aWork.claim)
        return true;
    // An unresolved tap has no grant. An absent reference can be removed when its cell loads.
    if (PendingTap(aWork.step) || (aWork.waiting && std::holds_alternative<RemoveReference>(aWork.step)))
        return false;
    return !std::holds_alternative<std::monostate>(aWork.step);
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

Placement AfterPlacement(BodyAccess aResult)
{
    if (aResult == BodyAccess::Busy)
        return Placement::Pending;
    if (aResult == BodyAccess::Unloaded)
        return Placement::Unloaded;
    return Placement::None;
}

bool CancelTap(const ObjectStep& aStep, ActorLife aCurrent)
{
    const auto actor = PendingTap(aStep);
    return actor && *actor != aCurrent;
}

bool ReleasePlacement(LifeId aLife, const ObjectWork* apWork, const LooseItem* apItem, ActionId aAction)
{
    return aLife == LifeId{} && apWork && apWork->placement != Placement::None && SupersedesHand(apItem, aAction);
}

bool NewLanding(const LooseItem& aItem, const LooseItem* apOld)
{
    return aItem.drop && aItem.present && !apOld;
}

PlacementStep NextPlacement(const ObjectWork& aWork, const LooseItem* apItem, bool aGrips)
{
    if (aWork.placement == Placement::Free)
        return PlacementStep::Free;
    if (aWork.placement != Placement::Pending || aWork.claim)
        return PlacementStep::Skip;
    return aGrips && apItem && apItem->present ? PlacementStep::Place : PlacementStep::Absent;
}

bool FreeBeforeUse(const ObjectStep& aStep)
{
    return std::holds_alternative<CollectStack>(aStep) || std::holds_alternative<RemoveReference>(aStep);
}

bool CollectNow(const ObjectStep& aStep, SubjectId aObject, const LocalObject& aSeen)
{
    return std::holds_alternative<CollectStack>(aStep) && aSeen.held != aObject;
}

ObjectWake WakeObject(const LooseItem* apItem, const ObjectWork* apWork, PlayerId aHere, ActorLife aActor)
{
    const bool replay = apItem && apItem->present && apItem->grip && apItem->grip->writer != aHere && apItem->pose.tick;
    const auto* tap = apWork ? std::get_if<AwaitReference>(&apWork->step) : nullptr;
    return {replay || (apWork && apWork->placement == Placement::Unloaded), tap != nullptr,
            tap && tap->actor == aActor};
}

bool ResumeCollection(const ObjectWork& aWork)
{
    return std::holds_alternative<CollectStack>(aWork.step);
}

LocalTap StartTap(const LocalObject& aSeen, const ObjectWork* apWork)
{
    if (!aSeen.inWorld)
        return !apWork || std::holds_alternative<std::monostate>(apWork->step) ? LocalTap::Wait : LocalTap::Ignore;
    return *aSeen.inWorld && aSeen.stack ? LocalTap::Request : LocalTap::Ignore;
}

bool CanTap(bool aPresenting, bool aAccepting)
{
    return !aPresenting && aAccepting;
}

CollectPlan PrepareCollection(bool aPending, const std::optional<Bag>& aBefore, const Quantity& aStack,
                              const LocalObject& aSeen)
{
    if (aPending)
        return {FollowUp::Next};
    if (!aBefore)
        return {FollowUp::Wait};
    const auto it = aBefore->find(aStack.item);
    const auto held = it == aBefore->end() ? 0 : it->second;
    const auto step = DecidePickup(aStack, aSeen, held);
    if (step == PickupStep::Wait)
        return {FollowUp::Wait};
    return {FollowUp::Done, held, step == PickupStep::Reject};
}

PickupResult AfterCollection(bool aCalled, int32_t aCount)
{
    return aCalled ? PickupResult{aCount, FollowUp::Done} : PickupResult{0, FollowUp::Next};
}
} // namespace Coop
