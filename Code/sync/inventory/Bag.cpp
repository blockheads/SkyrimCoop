#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <core/Session.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Bag.h>
#include <inventory/rules/Amounts.h>
#include <core/Lookup.h>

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
        if (!ReadyBase(aBase, aBase, m_readbacks.contains(aBase), Collecting(aBase)))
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
    const auto ready = [&](ItemId aItem) {
        return ReadyBase(aBase, aItem, m_readbacks.contains(aItem), Collecting(aItem));
    };
    for (auto change : LocalChanges(m_view, m_adjustments, aBase, aCurrent))
    {
        if (!ready(change.item.base))
        {
            StackChanged(change.item.base);
            continue;
        }
        for (auto it = m_dropped.begin(); change.delta < 0 && it != m_dropped.end();)
        {
            auto& [ref, ground] = *it++;
            const auto debit = DropDebit(change, ground);
            if (!debit)
                continue;
            const auto previous = m_change;
            ReportChange(*debit, {}, ground.site);
            if (!RecordOriginal(previous, m_change))
                break;
            change.delta += ground.stack.count;
            m_originals.emplace(m_change, OriginalDrop{ref, ground});
            m_dropped.erase(ref);
        }
        // Send the observed edit before its two stack deltas, while the host can still check the old list.
        if (const auto edit = AliasLoss(change, m_view, aCurrent, m_session.AcceptingInput()))
        {
            auto* aliases = m_port.Aliases();
            auto step = ReportAliasLoss(*edit, aliases != nullptr, {});
            if (step == AliasLossStep::Inspect)
                step = ReportAliasLoss(*edit, true, aliases->AliasGone(change.item));
            if (step == AliasLossStep::Hold)
                continue;
            if (step == AliasLossStep::Report)
                m_session.Send(MessageFrom<RequestAliasEdit>({m_actor, *edit}));
        }
        while (const auto paid = PayLesson(change, m_lessons.empty() ? nullptr : &m_lessons.front()))
        {
            auto& bill = m_lessons.front();
            ReportChange({change.item, -paid}, bill.trainer, {});
            change.delta += paid;
            bill.paid -= paid;
            if (!bill.paid)
                m_lessons.pop_front();
        }
        if (change.delta)
            Applied(change);
    }
    if (ready(kGold))
        m_lessons.clear();
    // A script can take or bind the new reference before we read the bag. No proven loss,
    // no shared object. Let Skyrim continue handling the private reference.
    std::erase_if(m_dropped, [&](const auto& aRow) {
        const auto base = aRow.second.stack.item.base;
        return ready(base) && m_port.Drops()->ReleaseDrop(aRow.first, nullptr);
    });
}

void Inventory::Trained(ActorLife aTrainer, int32_t aPaid)
{
    if (const auto bill = QueueLesson(aTrainer, aPaid))
    {
        m_lessons.push_back(*bill);
        StackChanged(kGold);
    }
}

void Inventory::Applied(const Amount& aAmount)
{
    ReportChange(aAmount, {}, {});
}

void Inventory::ReportChange(const Amount& aAmount, std::optional<ActorLife> aTrainer, std::optional<DropSite> aDrop)
{
    const auto plan = PlanChange(aAmount, m_readbacks.contains(aAmount.item.base), m_echo,
                                 m_session.AcceptingInput(), m_view);
    if (plan.clearEcho)
        m_echo.reset();
    if (plan.total)
    {
        AccountLocal(aAmount.item, aAmount.delta);
        m_view.amounts[aAmount.item] = *plan.total;
        if (plan.mark)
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
    auto* pending = Find(m_readbacks, item.base);
    const auto plan = AfterTransfer(aAmount, pending);
    if (plan.mark)
        m_marks.insert(item);
    m_dirty = true;
    if (plan.expected)
        (*pending)[item] = *plan.expected;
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
    if (!ReadyToDress(m_adjustments.contains(StackKey{item}), m_readbacks.contains(item), Collecting(item)))
        return;
    const auto current = m_port.ReadStacks(item);
    if (!current)
        return;
    const auto held = StoryClothes(*current, item);
    const auto step = AfterDress(held ? std::optional{m_port.Dress(*held)} : std::nullopt);
    if (step == DressStep::Retry)
        return;
    if (step == DressStep::Review)
        ReviewBag();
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
        if (!ReadyToAdjust(work, m_readbacks.contains(item.base), Collecting(item.base), m_changed.contains(item.base)))
            continue;

        const auto before = m_port.CountStack(item);
        int32_t sent{};
        if (before)
            if (const auto delta = Missing(m_view.CountStack(item), *before))
            {
                m_echo = Amount{item, delta};
                sent = m_port.Adjust(item, *before, delta);
                m_echo.reset();
            }
        const auto result = ResolveAdjustment(m_view.CountStack(item), before, sent);
        if (result.refresh)
        {
            submitted = true;
            StackChanged(item.base);
        }
        if (result.next == FollowUp::Done)
            m_adjustments.erase(current);
        else
        {
            if (result.expected)
                work.before = result.expected;
            work.waiting = result.next == FollowUp::Wait;
        }
    }
    // Complete admission on this frame when no native reader outlives the write.
    if (submitted)
        RefreshStacks();
}
} // namespace Coop
