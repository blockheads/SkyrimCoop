#include <Messages/InventoryMessages.h>
#include <inventory/HostInventory.h>
#include <inventory/rules/Accounting.h>
#include <inventory/rules/Amounts.h>
#include <party/rules/Payment.h>

namespace Coop
{
void HostInventory::OnReport(PlayerId aSender, const Report& aReport)
{
    auto& last = m_reports[aSender];
    const auto& item = aReport.amount.item;
    const auto edit = DecideReport(FindPlayer(aSender), aReport, last, CountStack(aSender, item));
    if (!edit)
        return;
    last = aReport.change;
    const auto effect = ApplyReport(aSender, m_host, aReport, *edit, FindBag(m_host), FindBag(aSender));
    if (!effect.apply)
        return;
    if (edit->accepted)
        m_roster.Edit().at(aSender).bag[item] += edit->accepted;
    if (effect.gold)
        m_gold[aSender].reported += edit->accepted;
    if (effect.drop)
        ReserveDrop(aSender, aReport, edit->accepted);
    if (effect.tuition)
        m_payments.push_back(*effect.tuition);
    if (edit->correction)
        m_out.SendTo(aSender, MessageFrom<NotifyAmount>({item, edit->correction}));
}

int64_t HostInventory::CountItem(PlayerId aPlayer, ItemId aItem, ItemScope aScope) const
{
    const auto* bag = FindBag(aPlayer);
    return bag ? Coop::CountItem(*bag, aItem, aScope) : 0;
}

std::vector<Holding> HostInventory::Payers(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const
{
    switch (QuantitySource(aContext, aItem))
    {
    case Source::Specific:
        return {}; // The quest alias moves through its own transfer.
    case Source::Personal:
        return {{aPlayer, CountItem(aPlayer, aItem, ItemScope::Spendable)}};
    case Source::Party:
        break;
    }
    std::vector<Holding> holdings;
    holdings.reserve(m_order.size());
    for (const auto player : m_order)
        holdings.push_back({player, CountItem(player, aItem, ItemScope::Spendable)});
    return holdings;
}

int64_t HostInventory::QuantityFor(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const
{
    return Combined(Payers(aPlayer, aItem, aContext));
}

void HostInventory::Debit(PlayerId aPlayer, ItemId aItem, int64_t aCount)
{
    for (const auto& change : StackDebits(Contents(aPlayer), aItem, aCount))
    {
        Change(aPlayer, change);
        if (PaidGold(change))
            m_gold[aPlayer].paid -= change.delta;
    }
}

std::vector<Holding> HostInventory::TakeSpending(GameLoop)
{
    std::vector<Holding> spent;
    // Native changes arrive one stack at a time. Regrouping the same coins costs nothing.
    for (const auto& [player, gold] : m_gold)
    {
        if (const auto cost = SpentGold(player, gold.paid, gold.reported))
            spent.push_back(*cost);
    }
    m_gold.clear();
    return spent;
}

void HostInventory::Charge(PlayerId aPicker, ItemId aItem, int64_t aRequest, const QuantityContext& aContext)
{
    const auto holdings = Payers(aPicker, aItem, aContext);
    const auto cost = ChargeType(aItem);
    for (const auto& debit : Split(aRequest, holdings, cost, aPicker))
        if (debit.count)
            Debit(debit.player, aItem, debit.count);
}
} // namespace Coop
