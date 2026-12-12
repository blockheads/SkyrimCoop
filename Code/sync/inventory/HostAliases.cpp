#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Take.h>
#include <party/rules/Ownership.h>

namespace Coop
{
void HostInventory::OnAliasEdit(PlayerId aSender, const ObservedAlias& aReport)
{
    const auto* owner = FindPlayer(aSender);
    const auto& edit = aReport.edit;
    if (!owner || owner->body != aReport.player || !FindPlayer(m_host) || !edit.before.WellFormed() ||
        CountStack(aSender, edit.before) != 1 || !MatchAliasEdit(Contents(aSender), edit))
        return;
    // Only a confirmed host change reaches the party. A guest cannot order an alias destroyed by
    // reporting a loss, and an echo of an improvement no longer matches the host's previous list.
    if (aSender == m_host)
        m_out.Publish(MessageFrom<NotifyAliasEdit>(edit));
    else if (edit.after && Eligible(owner, aReport.player) && MatchAliasEdit(Contents(m_host), edit))
        m_out.SendTo(m_host, MessageFrom<NotifyAliasEdit>(edit));
}

void HostInventory::ScriptCharge(PlayerId aPicker, ItemId aItem, uint32_t aCount,
                                 const QuantityContext& aContext, bool aWorld)
{
    // An unfiltered RemoveItem on a guest normally spends its private stack. If its only item is
    // the quest list, ask the host to remove the original first and await its real bag observation.
    if (aWorld && aCount == 1 && aContext.operation == Operation::Personal && aItem != kGold &&
        FindPlayer(aPicker) && FindPlayer(m_host))
        if (const auto edit = LastAlias(Contents(aPicker), aItem); edit && MatchAliasEdit(Contents(m_host), *edit))
        {
            m_out.SendTo(m_host, MessageFrom<NotifyAliasEdit>(*edit));
            return;
        }
    Charge(aPicker, aItem, aCount, aContext);
}

bool HostInventory::TakeBound(PlayerId aFinder, ActorLife aActor, SubjectId aSource, const StackKey& aActual)
{
    const GrantFacts facts{.item = aActual, .operation = GrantOperation::Transfer, .source = GrantSource::Holder};
    if (ClassifyGrant(facts) != Grant::Shared)
        return false;
    const auto* registered = Find(m_aliases, aActual.alias);
    if ((registered && registered->item != aActual.base) || !aActual.WellFormed() ||
        aActual.alias == SubjectId{} || aSource == SubjectId{})
        m_out.SendTo(aFinder, MessageFrom<NotifyUnavailable>({aSource, Reason::TransferFailed}));
    else
    {
        RegisterAlias({aActual.alias, aSource, aActual.base});
        OnAlias(aFinder, {aActor, aSource, aActual.alias});
    }
    return true;
}

void HostInventory::RegisterAlias(const AliasStack& aList)
{
    if (m_aliases.emplace(aList.stack, aList).second)
        m_out.Publish(MessageFrom<NotifyAlias>(aList));
}

void HostInventory::OnAlias(PlayerId aSender, const AliasTake& aRequest)
{
    const auto id = aRequest.stack;
    if (const auto* pending = Find(m_pending, id); pending && pending->work.move.placed)
        return m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>({id, Reason::Held}));
    const auto* list = Find(m_aliases, id);
    const auto* host = FindPlayer(m_host);
    if (!host)
        return m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>({id, Reason::Ineligible}));
    switch (DecideAlias(FindPlayer(aSender), list, aRequest, m_pending.contains(id)))
    {
    case AliasStart::Refuse:
        return m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>({id, Reason::Gone}));
    case AliasStart::Queue:
        m_pending.at(id).waiting.emplace_back(aSender, aRequest);
        return;
    case AliasStart::Start: {
        const AliasMove move{m_out.NewAction(), aSender, aRequest.actor, *list, host->body};
        m_pending.emplace(id, Transfer{{move, AliasOperation::Move}});
        return;
    }
    }
}

bool HostInventory::EligibleMove(const AliasMove& aMove) const
{
    if (aMove.placed)
    {
        const auto* item = Find(m_objects, aMove.list.source);
        if (!item || !item->present || *aMove.placed != Quantity{item->item, item->count})
            return false;
        const auto current = PlacedAlias(item->object, item->item);
        return CanMove(aMove, FindPlayer(aMove.finder), FindPlayer(m_host), &current);
    }
    return CanMove(aMove, FindPlayer(aMove.finder), FindPlayer(m_host), Find(m_aliases, aMove.list.stack));
}

void HostInventory::BetweenFrames(Inventory& aLocal)
{
    for (auto& [id, transfer] : m_pending)
    {
        if (transfer.step != AliasStep::Ready)
            continue;
        const auto& work = transfer.work;
        if (work.operation == AliasOperation::Move && !EligibleMove(work.move))
            transfer.step = AliasStep::Reject;
        else
            transfer.step = ResolveAlias(&work, aLocal.Transfer(work));
    }
}

void HostInventory::AliasChanged(SubjectId aStack)
{
    m_changed.Post(aStack);
}

void HostInventory::Complete(bool aReadersFinished, const std::set<ItemId>& aChanged)
{
    const auto changed = m_changed.Drain();
    for (auto it = m_pending.begin(); it != m_pending.end();)
    {
        auto& [id, transfer] = *it++;
        auto& step = transfer.step;
        if (step == AliasStep::WaitForReaders)
        {
            if (transfer.work.operation == AliasOperation::Move && !EligibleMove(transfer.work.move))
                step = AliasStep::Reject;
            else if (aReadersFinished)
                step = AliasStep::Ready;
        }
        if (step == AliasStep::WaitForHolders &&
            (aChanged.contains(transfer.work.move.list.item) || std::ranges::find(changed, id) != changed.end()))
            step = AliasStep::Ready;
        // A move with no conclusive receipt can only be inspected. Never replay the mutation.
        if (step == AliasStep::Inspect || step == AliasStep::Ignore)
        {
            transfer.work.operation = AliasOperation::Inspect;
            step = AliasStep::Ready;
        }
        if (step == AliasStep::Commit || step == AliasStep::Reject)
            Finish(id);
    }
}

void HostInventory::Finish(SubjectId aStack)
{
    const auto finished = m_pending.extract(aStack);
    const auto& move = finished.mapped().work.move;
    if (move.placed)
    {
        auto& item = m_objects.at(move.list.source);
        if (finished.mapped().step != AliasStep::Commit)
        {
            m_out.Publish(MessageFrom<NotifyLooseItem>(item));
            return m_out.SendTo(move.finder, MessageFrom<NotifyUnavailable>({item.object, Reason::TransferFailed}));
        }
        const Taken taken{item.object, item.grip, move.finder, *move.placed};
        if (item.grip)
            m_hands.at(item.grip->writer).holding = {};
        item.grip.reset();
        item.present = false;
        m_images.erase(item.object);
        if (item.drop)
            item.drop->image = {};
        // Only the native bag change accounts for a binding. The receipt tells other games what to move.
        return m_out.Publish(MessageFrom<NotifyTaken>(taken));
    }
    auto& list = m_aliases.at(aStack);
    list.inParty = finished.mapped().step == AliasStep::Commit;
    m_out.Publish(MessageFrom<NotifyAlias>(list));
    if (list.inParty)
        m_out.Broadcast(MessageFrom<NotifyAliasMoved>({move.action, aStack, move.finder}));
    else
        m_out.SendTo(move.finder, MessageFrom<NotifyUnavailable>({aStack, Reason::TransferFailed}));

    // A refusal can start the next eligible move. Hand it the rest of the queue.
    auto& waiting = finished.mapped().waiting;
    while (!waiting.empty())
    {
        const auto [sender, request] = waiting.front();
        waiting.pop_front();
        OnAlias(sender, request);
        if (auto* next = Find(m_pending, aStack))
        {
            next->waiting.swap(waiting);
            return;
        }
    }
}
} // namespace Coop
