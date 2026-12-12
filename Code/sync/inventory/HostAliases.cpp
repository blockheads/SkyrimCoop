#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <utility>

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
        m_waiters[id].emplace_back(aSender, aRequest);
        return;
    case AliasStart::Start: {
        const AliasMove move{m_out.NewAction(), aSender, aRequest.actor, *list, m_players.at(m_host).body};
        m_pending.emplace(id, AliasWork{move, AliasOperation::Move});
        m_ready.insert(id);
        return;
    }
    }
}

void HostInventory::BetweenFrames(Inventory& aLocal)
{
    for (const auto id : std::exchange(m_ready, {}))
    {
        const auto work = m_pending.at(id);
        const auto& move = work.move;
        if (work.operation == AliasOperation::Move &&
            !CanMove(move, Find(m_players, move.finder), Find(m_players, m_host), Find(m_aliases, id)))
            m_results.push_back({move, AliasAccess::Cancelled});
        else
            m_results.push_back(aLocal.Transfer(work));
    }
}

void HostInventory::AliasChanged(SubjectId aStack)
{
    m_changed.Post(aStack);
}

void HostInventory::Complete(bool aReadersFinished)
{
    for (const auto& result : std::exchange(m_results, {}))
    {
        const auto id = result.move.list.stack;
        const auto step = ResolveAlias(Find(m_pending, id), result);
        switch (step)
        {
        case AliasStep::Ignore:
            continue;
        case AliasStep::Inspect:
            m_pending.at(id).operation = AliasOperation::Inspect;
            m_ready.insert(id);
            continue;
        case AliasStep::WaitForReaders:
            m_readers.insert(id);
            continue;
        case AliasStep::WaitForHolders:
            m_uncertain.insert(id);
            continue;
        case AliasStep::Commit:
        case AliasStep::Reject:
            Finish(result.move, step);
            break;
        }
    }
    for (const auto id : m_changed.Drain())
        if (m_uncertain.erase(id))
            m_ready.insert(id);
    if (std::exchange(m_playersChanged, false))
    {
        for (const auto id : std::exchange(m_readers, {}))
        {
            const auto work = m_pending.at(id);
            const auto& move = work.move;
            if (work.operation == AliasOperation::Move &&
                !CanMove(move, Find(m_players, move.finder), Find(m_players, m_host), Find(m_aliases, id)))
                Finish(move, AliasStep::Reject);
            else
                m_readers.insert(id);
        }
    }
    if (aReadersFinished)
    {
        m_ready.merge(m_readers);
        m_readers.clear();
    }
}

void HostInventory::Finish(const AliasMove& aMove, AliasStep aStep)
{
    const auto id = aMove.list.stack;
    m_pending.erase(id);
    auto& list = m_aliases.at(id);
    list.inParty = aStep == AliasStep::Commit;
    m_out.Publish(MessageFrom<NotifyAlias>(list));
    if (list.inParty)
        m_out.Broadcast(MessageFrom<NotifyAliasMoved>({aMove.action, id, aMove.finder}));
    else
        m_out.SendTo(aMove.finder, MessageFrom<NotifyUnavailable>({id, Reason::TransferFailed}));

    auto& waiting = m_waiters[id];
    while (!waiting.empty() && !m_pending.contains(id))
    {
        auto [sender, request] = waiting.front();
        waiting.pop_front();
        OnAlias(sender, request);
    }
    if (waiting.empty())
        m_waiters.erase(id);
}
} // namespace Coop
