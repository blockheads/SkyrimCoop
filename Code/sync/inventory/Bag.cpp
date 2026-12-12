#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <core/Session.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Drops.h>

namespace Coop
{
void Inventory::StackChanged(ItemId aBase)
{
    if (aBase != ItemId{})
        m_changed.insert(aBase);
}

void Inventory::RefreshStacks()
{
    if (m_review)
    {
        if (const auto all = m_port.ReadStacks({}))
        {
            m_review = false;
            m_changed.clear();
            ObserveChanges({}, *all);
            return;
        }
    }
    // Container and equip events may arrive together, or inside our own pickup or adjustment.
    // Compare one complete base after those writes settle, including keys that disappeared.
    std::erase_if(m_changed, [&](ItemId aBase) {
        if (m_readbacks.contains(aBase) || Collecting(aBase))
            return false;
        const auto current = m_port.ReadStacks(aBase);
        if (!current)
            return false;
        ObserveChanges(aBase, *current);
        return true;
    });
}

void Inventory::ObserveChanges(ItemId aBase, const Bag& aCurrent)
{
    // The hook and TESContainerChangedEvent describe the same loss. Split that loss once,
    // even for two drops of the same stack followed by a personal use in the same frame.
    const auto ready = [&](ItemId aItem) { return !m_readbacks.contains(aItem) && !Collecting(aItem); };
    for (auto change : LocalChanges(m_view, m_adjustments, aBase, aCurrent))
    {
        if (!ready(change.item.base))
        {
            StackChanged(change.item.base);
            continue;
        }
        // Send the observed edit before its two stack deltas, while the host can still check the old list.
        if (change.delta == -1 && change.item.alias != SubjectId{} && m_session.AcceptingInput())
        {
            if (const auto edit = ChangedAlias(m_view, change.item, aCurrent))
            {
                auto* aliases = m_port.Aliases();
                if (!edit->after && aliases && !aliases->AliasGone(change.item))
                    continue; // Keep the known list until a conclusive read.
                if (aliases)
                    m_session.Send(MessageFrom<RequestAliasEdit>({m_actor, *edit}));
            }
        }
        for (auto it = m_dropped.begin(); change.delta < 0 && it != m_dropped.end();)
        {
            auto& [ref, ground] = *it++;
            if (!MatchesDrop(change, ground.stack))
                continue;
            const auto previous = m_change;
            ReportChange({change.item, -ground.stack.count}, {}, ground.site);
            if (previous == m_change)
                break;
            change.delta += ground.stack.count;
            m_originals.emplace(m_change, Original{ref, ground});
            m_dropped.erase(ref);
        }
        // The payment event gives the total, but only the bag tells which lists paid it.
        while (change.item.base == kGold && !change.item.RequiresActorState() && change.delta < 0 && !m_lessons.empty())
        {
            auto& bill = m_lessons.front();
            const auto paid = std::min(-change.delta, bill.paid);
            ReportChange({change.item, -paid}, bill.trainer, {});
            change.delta += paid;
            bill.paid -= paid;
            if (!bill.paid)
                m_lessons.pop_front();
        }
        if (change.delta)
            Applied(change);
    }
    if ((aBase == ItemId{} || aBase == kGold) && ready(kGold))
        m_lessons.clear();
    // A script can take or bind the new reference before we read the bag. No proven loss,
    // no shared object. Let Skyrim continue handling the private reference.
    std::erase_if(m_dropped, [&](const auto& aRow) {
        const auto base = aRow.second.stack.item.base;
        return (aBase == ItemId{} || aBase == base) && ready(base) && m_port.Drops()->ReleaseDrop(aRow.first, nullptr);
    });
}

void Inventory::Trained(ActorLife aTrainer, int32_t aPaid)
{
    if (aPaid > 0)
    {
        m_lessons.push_back({aTrainer, aPaid});
        StackChanged(kGold);
    }
}

void Inventory::Applied(const Amount& aAmount)
{
    ReportChange(aAmount, {}, {});
}

void Inventory::ReportChange(const Amount& aAmount, std::optional<ActorLife> aTrainer, std::optional<DropSite> aDrop)
{
    // These native changes are counted together by the pickup's before/after inventory reads.
    if (m_readbacks.contains(aAmount.item.base))
        return;
    // Only our own write is an echo. A script can change another item in the same call.
    if (m_echo == aAmount)
    {
        m_echo.reset();
        return;
    }
    if (!m_session.AcceptingInput() || !aAmount.item.WellFormed() || !aAmount.delta || aAmount.delta == INT32_MIN)
        return;
    auto& total = m_view.amounts[aAmount.item];
    if (const auto next = ApplyAmount(total, aAmount.delta))
    {
        AccountLocal(aAmount.item, aAmount.delta);
        total = *next;
        if (aAmount.item.HasBinding() && total > 0)
            m_marks.insert(aAmount.item);
        m_dirty = true;
        m_session.Send(MessageFrom<RequestAmount>({m_actor, ++m_change, aAmount, aTrainer, aDrop}));
    }
}

void Inventory::Transferred(const Amount& aAmount)
{
    const auto& [item, delta] = aAmount;
    AccountLocal(item, delta);
    m_view.amounts[item] += delta;
    if (delta > 0 && item.HasBinding())
        m_marks.insert(item);
    m_dirty = true;
    // A reader may have interrupted an earlier pickup's readback of this same base.
    if (const auto pending = m_readbacks.find(item.base); pending != m_readbacks.end())
    {
        auto& expected = pending->second[item];
        expected = static_cast<int32_t>(std::clamp<int64_t>(int64_t{expected} + delta, 0, INT32_MAX));
    }
    // A script may have consumed or equipped it in the call. Report the actual result.
    StackChanged(item.base);
}

void Inventory::AccountLocal(const StackKey& aItem, int32_t aDelta)
{
    const auto row = m_adjustments.find(aItem);
    if (row == m_adjustments.end())
        return;
    auto& before = row->second.before;
    if (before)
        before = ApplyAmount(*before, aDelta);
}

void Inventory::DressPlayer()
{
    if (m_clothes.empty())
        return;
    const auto item = m_clothes.front();
    if (m_adjustments.contains(StackKey{item}) || Collecting(item) || m_readbacks.contains(item))
        return;
    const auto current = m_port.ReadStacks(item);
    if (!current)
        return;
    if (const auto held = StoryClothes(*current, item))
    {
        if (!m_port.Dress(*held))
            return;
        // The equip can also take another garment off.
        ReviewBag();
    }
    m_clothes.pop_front();
}

void Inventory::AdjustStacks()
{
    bool submitted = false;
    for (auto it = m_adjustments.begin(); it != m_adjustments.end();)
    {
        const auto current = it++;
        const auto& item = current->first;
        auto& work = current->second;
        if (work.waiting || m_readbacks.contains(item.base) || Collecting(item.base) || m_changed.contains(item.base))
            continue;

        const auto before = m_port.CountStack(item);
        int32_t sent{};
        if (before)
            if (const auto delta = Missing(m_view.CountStack(item), *before))
            {
                m_echo = Amount{item, delta};
                sent = m_port.Adjust(item, *before, delta);
                m_echo.reset();
                // The add may have equipped or consumed the stack already. Reconcile all its keys on a fresh read.
                if (sent)
                {
                    submitted = true;
                    StackChanged(item.base);
                }
            }
        const auto next = AfterAdjust(m_view.CountStack(item), before, sent);
        if (next == FollowUp::Done)
            m_adjustments.erase(current);
        else
        {
            if (before)
                work.before = int64_t{*before} + sent;
            work.waiting = next == FollowUp::Wait;
        }
    }
    // Complete admission on this frame when no native reader outlives the write.
    if (submitted)
        RefreshStacks();
}
} // namespace Coop
