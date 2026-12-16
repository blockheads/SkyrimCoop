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
    const auto audience =
        AcceptAliasEdit(aSender, m_host, aReport, FindPlayer(aSender), FindBag(aSender), FindBag(m_host));
    if (audience == AliasAudience::Party)
        m_out.Publish(MessageFrom<NotifyAliasEdit>(aReport.edit));
    if (audience == AliasAudience::Host)
        m_out.SendTo(m_host, MessageFrom<NotifyAliasEdit>(aReport.edit));
}

void HostInventory::ScriptCharge(PlayerId aPicker, ItemId aItem, uint32_t aCount,
                                 const QuantityContext& aContext, bool aWorld)
{
    // An unfiltered RemoveItem on a guest normally spends its private stack. If its only item is
    // the quest list, ask the host to remove the original first and await its real bag observation.
    if (const auto edit = ChargeAlias(aWorld, aContext.operation, aItem, aCount, FindBag(aPicker), FindBag(m_host)))
        return m_out.SendTo(m_host, MessageFrom<NotifyAliasEdit>(*edit));
    Charge(aPicker, aItem, aCount, aContext);
}

void HostInventory::BetweenFrames(Inventory& aLocal)
{
    for (auto& [id, transfer] : m_pending)
    {
        if (transfer.step != AliasStep::Ready)
            continue;
        const auto& work = transfer.work;
        if (!CanRunAlias(work, FindPlayer(work.move.finder), FindPlayer(m_host),
                         Find(m_objects, work.move.list.source)))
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
        const auto& move = transfer.work.move;
        const auto next = ResumeAlias(step, transfer.work, FindPlayer(move.finder), FindPlayer(m_host),
                                      Find(m_objects, move.list.source), aReadersFinished, aChanged, aAppeared);
        step = next.step;
        transfer.work.operation = next.operation;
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
