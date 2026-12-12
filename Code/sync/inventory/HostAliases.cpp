#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>

namespace Coop
{
void HostInventory::RegisterAlias(const AliasStack& aList)
{
    if (m_aliases.emplace(aList.stack, aList).second)
        m_out.Publish(MessageFrom<NotifyAlias>(aList));
}

void HostInventory::OnAlias(PlayerId aSender, const AliasTake& aRequest)
{
    const auto id = aRequest.stack;
    const auto* list = Find(m_aliases, id);
    switch (DecideAlias(Find(m_players, aSender), list, aRequest, m_pending.contains(id)))
    {
    case AliasStart::Refuse:
        return m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>({id, Reason::Gone}));
    case AliasStart::Queue:
        m_pending.at(id).waiting.emplace_back(aSender, aRequest);
        return;
    case AliasStart::Start: {
        const AliasMove move{m_out.NewAction(), aSender, aRequest.actor, *list, m_players.at(m_host).body};
        m_pending.emplace(id, Transfer{{move, AliasOperation::Move}});
        return;
    }
    }
}

bool HostInventory::EligibleMove(const AliasMove& aMove) const
{
    return CanMove(aMove, Find(m_players, aMove.finder), Find(m_players, m_host), Find(m_aliases, aMove.list.stack));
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

void HostInventory::Complete(bool aReadersFinished)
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
        if (step == AliasStep::WaitForHolders && std::ranges::find(changed, id) != changed.end())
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
