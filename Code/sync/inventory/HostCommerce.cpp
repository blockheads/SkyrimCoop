#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Commerce.h>
#include <party/rules/Payment.h>

namespace Coop
{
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
    if (!listing || !m_players.contains(aPlayer))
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
    const auto result = DecideTrade(Find(m_players, aSender), stock ? &*stock : nullptr, aTrade,
                                    Count(aSender, aTrade.item), Count(aSender, kGold), till ? *till : 0);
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
    Change(aSender, {aTrade.item, edit.goods});
    Change(aSender, {kGold, edit.gold});
    SendOffers(key, listing);
}

void HostInventory::OnReport(PlayerId aSender, const Report& aReport)
{
    auto& last = m_reports[aSender];
    const auto& item = aReport.amount.item;
    const auto edit = DecideReport(Find(m_players, aSender), aReport, last, Count(aSender, item));
    if (!edit)
        return;
    last = aReport.change;
    m_bags.at(aSender)[item] += edit->accepted;
    if (edit->correction)
        m_out.SendTo(aSender, MessageFrom<NotifyAmount>({item, edit->correction}));
}

std::vector<Holding> HostInventory::Holdings(ItemId aItem) const
{
    std::vector<Holding> holdings;
    holdings.reserve(m_order.size());
    for (const auto player : m_order)
        holdings.push_back({player, Count(player, aItem)});
    return holdings;
}

int64_t HostInventory::QuantityFor(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const
{
    switch (QuantitySource(aContext, aItem))
    {
    case Source::Party:
        return Combined(Holdings(aItem));
    case Source::Personal:
        return Count(aPlayer, aItem);
    case Source::Specific:
        return 0; // Specific lists go through targeted moves.
    }
    return 0;
}

void HostInventory::Charge(PlayerId aPicker, ItemId aItem, int64_t aRequest, const QuantityContext& aContext)
{
    auto holdings = Holdings(aItem);
    switch (QuantitySource(aContext, aItem))
    {
    case Source::Specific:
        return;
    case Source::Personal:
        holdings = {{aPicker, Count(aPicker, aItem)}};
        break;
    case Source::Party:
        break;
    }
    const auto debits = Split(aRequest, holdings, aItem == kGold ? Cost::Gold : Cost::Goods, aPicker);
    for (const auto debit : debits)
        if (debit.count)
            Change(debit.player, {aItem, -debit.count});
}
} // namespace Coop
