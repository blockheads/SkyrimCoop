#include <algorithm>
#include <inventory/rules/Pickup.h>

namespace Coop
{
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
} // namespace Coop
