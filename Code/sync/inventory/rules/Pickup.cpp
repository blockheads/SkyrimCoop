#include <algorithm>
#include <inventory/rules/Pickup.h>
#include <utility>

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

bool LeftToScript(bool aHostPlayer, SubjectId aObject, const LocalObject& aSeen)
{
    return !aHostPlayer && aSeen.blocked && !SessionDrop(aObject);
}

bool TellGrab(bool aHostPlayer, const Taker* apPlayer, const LooseItem* apKnown, const ScriptGrab& aGrab)
{
    return !aHostPlayer && Eligible(apPlayer, aGrab.actor) && (!apKnown || apKnown->present);
}

std::variant<Taken, Unavailable> DecideTake(PlayerId aSender, const Taker* apPlayer, const LooseItem* apItem,
                                            const Take& aTap, int32_t aHeld)
{
    if (const auto reason = RefuseTap(apPlayer, apItem, aTap))
        return Unavailable{aTap.object, *reason};
    if (!apItem || !apItem->item.WellFormed() || apItem->count <= 0)
        return Unavailable{aTap.object, Reason::Gone};

    Quantity stack{apItem->item, apItem->count};
    if (aTap.seen != stack)
        return Unavailable{.object = aTap.object,
                           .reason = Reason::DifferentStack,
                           .roll = RollCorrection{aTap.actor, aTap.seen.item.base, std::move(stack)}};
    if (aHeld > INT32_MAX - stack.count)
        return Unavailable{aTap.object, Reason::Overflow};
    return Taken{apItem->object, apItem->grip, aSender, std::move(stack), aTap.theft};
}

RollStep DecideHostPick(SubjectId aObject, ItemId aBase, const LocalObject& aLocal)
{
    if (aObject == SubjectId{} || aBase == ItemId{} || !StackKey{aBase}.WellFormed())
        return RollStep::Reject;
    if (!aLocal.inWorld)
        return RollStep::Wait;
    if (!*aLocal.inWorld || aLocal.held == aObject || !aLocal.stack || !aLocal.leveled ||
        aLocal.stack->item.HasBinding() || aLocal.stack->item.base == aBase)
        return RollStep::Reject;
    return RollStep::Match;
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
        // A quest can bind an item already lying here. The host's own reference shows it.
        auto item = aSeen->item;
        if (!apKnown->item.HasBinding())
        {
            item.alias = {};
            item.quest = false;
        }
        if (item != apKnown->item || aSeen->count != apKnown->count)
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
        aTaken.stack.count <= 0 || !aTaken.stack.item.WellFormed() || (aTaken.bought && aTaken.theft))
        return Receipt::Ignore;
    if (aTaken.stack.item.HasBinding())
        return Receipt::Shared;
    return aTaken.winner == aHere ? Receipt::Collect : Receipt::Remove;
}

bool CanCollect(OpenBag aMenu, bool aBought)
{
    // Skyrim's own sale (13771) picks the item up with its shop still open. Every other pickup waits for the menu.
    return aMenu == OpenBag::None || (aBought && aMenu == OpenBag::Barter);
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
