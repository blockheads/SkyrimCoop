#include <inventory/rules/Objects.h>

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

ClearStep DecideClear(SubjectId aId, const LocalObject& aSeen, std::optional<NativeGrip> aHand, const ObjectStep& aStep)
{
    // A refused press cannot clear a later one. A taken item must leave every hand.
    const auto* refused = std::get_if<ReleaseHand>(&aStep);
    if (refused && aHand != refused->press)
        return ClearStep::Done;
    if (aSeen.held == aId)
        return aHand && aHand->object == aId ? ClearStep::Release : ClearStep::WatchGrip;
    if (refused)
        return ClearStep::Done;
    if (!aSeen.inWorld)
        return ClearStep::Wait;
    // A quest can bind a taken item's reference before it goes, and an alias names whatever fills it now.
    const auto* removal = std::get_if<RemoveReference>(&aStep);
    const bool deleted = removal && removal->deleted;
    if (aSeen.stack && aSeen.stack->item.HasBinding() && (!deleted || aSeen.stack->item.alias == aId))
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

ObjectWork AfterCellLoad(ObjectWork aWork)
{
    if (std::holds_alternative<HostPick>(aWork.step) || std::holds_alternative<RemoveReference>(aWork.step))
        aWork.waiting = false;
    if (aWork.placement == Placement::Unloaded)
        aWork.placement = Placement::Pending;
    return aWork;
}
} // namespace Coop
