#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Commerce.h>
#include <party/rules/Payment.h>

namespace Coop
{
void HostInventory::InterruptOffers(GameLoop)
{
    for (auto& [key, listing] : m_stock)
    {
        listing.quotes.clear();
        ++listing.revision;
    }
}

void HostInventory::Restock(OfferKey aKey, int32_t aCount, int32_t aTill)
{
    auto& listing = m_stock[aKey];
    listing.count = aCount;
    ++listing.revision;
    m_tills[aKey.merchant] = aTill;
    SendOffers(aKey, listing);
}

void HostInventory::Quote(PlayerId aPlayer, OfferKey aKey, Prices aPrices)
{
    auto* listing = Find(m_stock, aKey);
    if (!listing || !FindPlayer(aPlayer))
        return;
    listing->quotes[aPlayer] = aPrices;
    m_out.SendTo(aPlayer, MessageFrom<NotifyStock>(listing->Offer(aKey, aPrices)));
}

Stock HostInventory::Listing::Offer(OfferKey aKey, Prices aPrices) const
{
    return {aKey.merchant, aKey.item, revision, count, aPrices.buy, aPrices.sell};
}

std::optional<Stock> HostInventory::OfferFor(PlayerId aPlayer, OfferKey aKey) const
{
    const auto* listing = Find(m_stock, aKey);
    const auto* prices = listing ? Find(listing->quotes, aPlayer) : nullptr;
    if (!prices)
        return {};
    return listing->Offer(aKey, *prices);
}

void HostInventory::SendOffers(OfferKey aKey, const Listing& aListing)
{
    for (const auto& [player, prices] : aListing.quotes)
        m_out.SendTo(player, MessageFrom<NotifyStock>(aListing.Offer(aKey, prices)));
}

void HostInventory::OnTrade(PlayerId aSender, const Trade& aTrade)
{
    const OfferKey key{aTrade.merchant, aTrade.item};
    const auto stock = OfferFor(aSender, key);
    const auto* till = Find(m_tills, aTrade.merchant);
    const StackKey goods{aTrade.item}, gold{kGold};
    const auto funds = aTrade.side == Side::Buy ? Spendable(aSender, kGold) : CountStack(aSender, gold);
    const auto result = DecideTrade(FindPlayer(aSender), stock ? &*stock : nullptr, aTrade, CountStack(aSender, goods),
                                    funds, till ? *till : 0);
    if (const auto* reason = std::get_if<Reason>(&result))
    {
        if (stock)
            m_out.SendTo(aSender, MessageFrom<NotifyStock>(*stock));
        return m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>({aTrade.merchant, *reason}));
    }
    const auto edit = std::get<Exchange>(result);
    auto& listing = m_stock.at(key);
    listing.count -= edit.goods;
    ++listing.revision;
    m_tills.at(aTrade.merchant) -= edit.gold;
    Change(aSender, {goods, edit.goods});
    if (edit.gold < 0)
        Debit(aSender, kGold, -edit.gold);
    else if (edit.gold)
        Change(aSender, {gold, edit.gold});
    SendOffers(key, listing);
}

void HostInventory::OnReport(PlayerId aSender, const Report& aReport)
{
    auto& last = m_reports[aSender];
    const auto& item = aReport.amount.item;
    const auto edit = DecideReport(FindPlayer(aSender), aReport, last, CountStack(aSender, item));
    if (!edit)
        return;
    last = aReport.change;
    if (aSender != m_host && item.HasBinding())
    {
        const auto* host = FindBag(m_host);
        if (!host || !CanReportBinding(*host, Contents(aSender), aReport.amount))
            return;
    }
    if (edit->accepted)
        m_roster.Edit().at(aSender).bag[item] += edit->accepted;
    if (item.base == kGold && !aReport.drop && edit->accepted)
        m_gold[aSender].reported += edit->accepted;
    if (aReport.drop)
        ReserveDrop(aSender, aReport, edit->accepted);
    else if (const auto due = TrainerPayment(aSender, m_host, aReport, edit->accepted))
        m_payments.push_back(*due);
    if (edit->correction)
        m_out.SendTo(aSender, MessageFrom<NotifyAmount>({item, edit->correction}));
}

int64_t HostInventory::CountItem(PlayerId aPlayer, ItemId aItem) const
{
    const auto* bag = FindBag(aPlayer);
    return bag ? Coop::CountItem(*bag, aItem) : 0;
}

int64_t HostInventory::Spendable(PlayerId aPlayer, ItemId aItem) const
{
    const auto* bag = FindBag(aPlayer);
    return bag ? Coop::CountItem(*bag, aItem, ItemScope::Spendable) : 0;
}

std::vector<Holding> HostInventory::Payers(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const
{
    switch (QuantitySource(aContext, aItem))
    {
    case Source::Specific:
        return {}; // The quest alias moves through its own transfer.
    case Source::Personal:
        return {{aPlayer, Spendable(aPlayer, aItem)}};
    case Source::Party:
        break;
    }
    std::vector<Holding> holdings;
    holdings.reserve(m_order.size());
    for (const auto player : m_order)
        holdings.push_back({player, Spendable(player, aItem)});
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
        if (aItem == kGold)
            m_gold[aPlayer].paid -= change.delta;
    }
}

std::vector<Holding> HostInventory::TakeSpending(GameLoop)
{
    std::vector<Holding> spent;
    // Native changes arrive one stack at a time. Regrouping the same coins costs nothing.
    for (const auto& [player, gold] : m_gold)
    {
        const auto cost = gold.paid + (gold.reported < 0 ? -gold.reported : 0);
        if (cost)
            spent.push_back({player, cost});
    }
    m_gold.clear();
    return spent;
}

void HostInventory::Charge(PlayerId aPicker, ItemId aItem, int64_t aRequest, const QuantityContext& aContext)
{
    const auto holdings = Payers(aPicker, aItem, aContext);
    const auto cost = aItem == kGold ? Cost::Gold : Cost::Goods;
    for (const auto& debit : Split(aRequest, holdings, cost, aPicker))
        if (debit.count)
            Debit(debit.player, aItem, debit.count);
}
} // namespace Coop
