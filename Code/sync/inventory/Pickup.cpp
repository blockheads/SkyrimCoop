#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Pickup.h>

namespace Coop
{
bool Inventory::PickUp(SubjectId aObject)
{
    if (m_presenting || !m_session.AcceptingInput())
        return false;
    const auto seen = m_port.Observe(aObject);
    if (!seen.inWorld)
    {
        auto& work = m_objects[aObject];
        if (std::holds_alternative<std::monostate>(work.step))
            work.step = AwaitReference{m_actor};
    }
    else if (*seen.inWorld && seen.stack)
        m_session.Send(MessageFrom<RequestTake>({aObject, m_actor, *seen.stack, m_port.WouldSteal(aObject)}));
    return true;
}

FollowUp Inventory::MatchRoll(SubjectId aObject, const RollCorrection& aRoll)
{
    auto step = DecideRoll(aObject, aRoll, m_port.Observe(aObject), m_actor);
    if (step == RollStep::Match)
    {
        m_port.MatchRoll(aObject, aRoll.previous, aRoll.expected.item.base);
        step = DecideRoll(aObject, aRoll, m_port.Observe(aObject), m_actor);
    }
    if (step == RollStep::Wait)
        return FollowUp::Wait;
    if (step == RollStep::Take)
        m_session.Send(MessageFrom<RequestTake>({aObject, m_actor, aRoll.expected, m_port.WouldSteal(aObject)}));
    return FollowUp::Done;
}

void Inventory::OnTaken(const Taken& aTaken)
{
    m_hostPicks.erase(aTaken.object); // a taken item leaves the world: no later pick of it to answer
    const auto* current = Find(m_view.objects, aTaken.object);
    const auto receipt = DecideReceipt(m_view.player, current, aTaken);
    switch (receipt)
    {
    case Receipt::Ignore:
        return;
    case Receipt::Shared: {
        const auto list = PlacedAlias(aTaken.object, aTaken.stack.item);
        const AliasMove move{.actor = m_actor, .list = list, .target = m_actor, .stack = aTaken.stack};
        m_mirrors.try_emplace(list.stack, MirrorMove{move});
        break;
    }
    case Receipt::Collect: {
        auto& total = m_view.amounts[aTaken.stack.item];
        const auto next = ApplyAmount(total, aTaken.stack.count);
        if (!next)
            return;
        // Credit once, whether a same-key host adjustment arrived before or after the grant.
        AccountLocal(aTaken.stack.item, aTaken.stack.count);
        total = *next;
        break;
    }
    case Receipt::Remove:
        break;
    }
    const auto pose = current ? current->pose : Pose{aTaken.object};
    m_view.objects[aTaken.object] = {aTaken.object, aTaken.stack.item, false, {}, pose, aTaken.stack.count};
    if (receipt == Receipt::Shared)
    {
        m_objects.erase(aTaken.object);
        return;
    }
    m_objects[aTaken.object] = {receipt == Receipt::Collect ? ObjectStep{CollectStack{aTaken.stack, aTaken.bought}}
                                                            : ObjectStep{RemoveReference{}}};
}

FollowUp Inventory::Collect(SubjectId aObject, const CollectStack& aPickup, LocalObject aSeen)
{
    const auto& stack = aPickup.stack;
    // The floor still shows the seller's item. Everything but its owner must match.
    if (aPickup.bought && aSeen.stack)
        aSeen.stack->item.owner = stack.item.owner;
    const auto base = stack.item.base;
    // Keep the next pickup of this base out of a pending native read.
    if (m_readbacks.contains(base))
        return FollowUp::Next;

    auto before = m_port.ReadStacks(base);
    if (!before)
        return FollowUp::Wait;
    const auto held = (*before)[stack.item];
    switch (DecidePickup(stack, aSeen, held))
    {
    case PickupStep::Wait:
        return FollowUp::Wait;
    case PickupStep::Reject:
        // A sale is paid for. Without its floor item, the buyer's bag is topped up to the host's count instead.
        if (aPickup.bought)
            m_adjustments[stack.item] = {};
        else
            Applied({stack.item, -stack.count});
        return FollowUp::Done;
    case PickupStep::Collect:
        break;
    }

    auto& expected = m_readbacks[base];
    expected = std::move(*before);
    const bool called = m_port.PickUp(aObject, stack, held, aPickup.bought);
    if (called)
        expected[stack.item] += stack.count;
    ReadBack(base);
    // Only a refusal before the original call is safe to retry.
    return called ? FollowUp::Done : FollowUp::Next;
}

void Inventory::Grabbed(SubjectId aObject)
{
    if (m_session.AcceptingInput())
        m_session.Send(MessageFrom<RequestScriptGrab>({aObject, m_actor}));
}

void Inventory::PlacedPicked(SubjectId aObject)
{
    if (aObject != SubjectId{})
        m_picks.insert(aObject);
}

void Inventory::PlacedDeleted(const LooseItem& aItem)
{
    m_deleted.push_back(aItem);
}

void Inventory::ArmHostPick(SubjectId aObject)
{
    // A tracked item (moved, dropped, held) has the host's record instead. A pending tap keeps its own step.
    const auto pick = m_hostPicks.find(aObject);
    if (pick == m_hostPicks.end() || m_view.objects.contains(aObject))
        return;
    auto& work = m_objects[aObject];
    if (std::holds_alternative<std::monostate>(work.step) || std::holds_alternative<HostPick>(work.step))
    {
        work.step = HostPick{pick->second};
        work.waiting = false;
    }
}

void Inventory::ReadBack(ItemId aBase)
{
    const auto current = m_port.ReadStacks(aBase);
    if (!current)
        return;

    // The original can run scripts or equip the item. Never refill its old key with Adjust.
    const auto changes = StackChanges(m_readbacks.at(aBase), *current);
    m_readbacks.erase(aBase);
    for (const auto& change : changes)
        Applied(change);
}
} // namespace Coop
