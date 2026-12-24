#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Pickup.h>
#include <utility>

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

bool HostInventory::EligibleMove(const AliasMove& aMove) const
{
    return CanMove(aMove, FindPlayer(aMove.finder), FindPlayer(m_host), Find(m_objects, aMove.list.source));
}

void HostInventory::BetweenFrames(Inventory& aLocal)
{
    RetireMissingDrops(aLocal);
    if (auto* grips = aLocal.m_port.Grips())
        for (const auto object : std::exchange(m_grabbed, {}))
            grips->Grabbed(object);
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

std::vector<Taken> HostInventory::Complete(bool aReadersFinished, const std::set<ItemId>& aChanged,
                                           std::span<const SubjectId> aAppeared)
{
    std::vector<Taken> committed;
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
        if (step == AliasStep::WaitForHolders && HoldersChanged(transfer.work.move, aChanged, aAppeared))
            step = AliasStep::Ready;
        // A move with no conclusive receipt can only be inspected. Never replay the mutation.
        if (step == AliasStep::Inspect || step == AliasStep::Ignore)
        {
            transfer.work.operation = AliasOperation::Inspect;
            step = AliasStep::Ready;
        }
        if (step != AliasStep::Commit && step != AliasStep::Reject)
            continue;
        auto taken = Finish(id);
        if (taken)
            committed.push_back(std::move(*taken));
    }
    return committed;
}

std::optional<Taken> HostInventory::Finish(SubjectId aStack)
{
    const auto finished = m_pending.extract(aStack);
    auto& move = finished.mapped().work.move;
    auto& item = m_objects.at(move.list.source);
    if (finished.mapped().step != AliasStep::Commit)
    {
        m_out.Publish(MessageFrom<NotifyLooseItem>(item));
        m_out.SendTo(move.finder, MessageFrom<NotifyUnavailable>({item.object, Reason::TransferFailed}));
        return {};
    }
    Taken taken{item.object, item.grip, move.finder, std::move(move.stack)};
    if (item.grip)
        m_hands.at(item.grip->writer).holding = {};
    Consume(item);
    // Only the native bag change accounts for a binding. The receipt tells other games what to move.
    m_out.Publish(MessageFrom<NotifyTaken>(taken));
    return taken;
}
} // namespace Coop
