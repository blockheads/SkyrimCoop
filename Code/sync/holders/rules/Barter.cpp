#include <holders/rules/Barter.h>
#include <party/rules/Payment.h>

namespace Coop
{
namespace
{
int32_t Count(const Bag& aBag, const StackKey& aItem)
{
    const auto row = aBag.find(aItem);
    return row == aBag.end() ? 0 : row->second;
}

bool ValidStock(const Bag& aStock)
{
    return std::ranges::all_of(aStock, [](const auto& aRow) {
        return aRow.first.WellFormed() && !aRow.first.HasBinding() && !aRow.first.cannotWear && aRow.second > 0;
    });
}

// Buy from the actual holders. A sale and the customer's payment go to the vendor chest when present.
bool Withdraw(Sale& aSale, const ShopStock& aStock, const StackKey& aItem, int32_t aCount)
{
    for (const bool chest : {false, true})
    {
        const auto count = Count(chest ? aStock.stored : aStock.carried, aItem);
        const auto take = std::min(count, aCount);
        if (take > 0)
            aSale.writes.push_back({chest, {aItem, count, -take}});
        aCount -= take;
    }
    return aCount == 0;
}

bool Deposit(Sale& aSale, const ShopStock& aStock, const StackKey& aItem, int32_t aCount)
{
    const auto held = Count(aStock.chest ? aStock.stored : aStock.carried, aItem);
    if (held > INT32_MAX - aCount)
        return false;
    if (aCount)
        aSale.writes.push_back({aStock.chest != 0, {aItem, held, aCount}});
    return true;
}
} // namespace

bool ValidShop(const ShopStock& aStock)
{
    return aStock.merchant.object != SubjectId{} && aStock.merchant.life != LifeId{} && aStock.revision != ActionId{} &&
           aStock.chest != 0x14 && aStock.chest < 0xff000000 && (aStock.chest || aStock.stored.empty()) &&
           ValidStock(aStock.carried) && ValidStock(aStock.stored);
}

std::variant<Sale, Reason> PlanBarter(const ShopStock& aStock, BarterPrice aPrice, const HolderMove& aSelection,
                                      const Bag& aBag)
{
    const auto& [item, count] = aSelection.stack;
    if (!ValidShop(aStock) || aPrice.revision != aStock.revision || count <= 0 || aPrice.unit < 0 ||
        !item.WellFormed() || item.base == kGold || item.RequiresActorState())
        return Reason::StaleOffer;

    const StackKey gold{kGold};
    const auto till = int64_t{Count(aStock.carried, gold)} + Count(aStock.stored, gold);
    if (till != aPrice.till)
        return Reason::StaleOffer;
    if (aPrice.unit > INT32_MAX / count)
        return Reason::Overflow;
    const auto total = count * aPrice.unit;
    Sale sale;
    switch (aSelection.action)
    {
    case HolderAction::Take:
        if (!Withdraw(sale, aStock, item, count))
            return Reason::StaleOffer;
        if (CountItem(aBag, kGold, ItemScope::Spendable) < total)
            return Reason::Insufficient;
        if (Count(aBag, item) > INT32_MAX - count || till > INT32_MAX - total || !Deposit(sale, aStock, gold, total))
            return Reason::Overflow;
        sale.player = StackDebits(aBag, kGold, total);
        sale.player.push_back({item, count});
        return sale;
    case HolderAction::Store: {
        // 50951 caps the agreed sale at the gold shown in the menu.
        const auto paid = std::min(total, aPrice.till);
        if (Count(aBag, item) < count || !Withdraw(sale, aStock, gold, paid))
            return Reason::Insufficient;
        if (Count(aBag, gold) > INT32_MAX - paid || !Deposit(sale, aStock, item, count))
            return Reason::Overflow;
        sale.player.push_back({item, -count});
        if (paid)
            sale.player.push_back({gold, paid});
        return sale;
    }
    default:
        return Reason::StaleOffer;
    }
}
} // namespace Coop
