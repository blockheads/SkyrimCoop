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

std::optional<Bag> PaySeller(Sale& aSale, const ShopStock& aStock, int32_t aPrice)
{
    Bag payment;
    for (const bool chest : {false, true})
    {
        const auto& purse = chest ? aStock.stored : aStock.carried;
        for (const auto& debit : StackDebits(purse, kGold, aPrice))
        {
            aSale.writes.push_back({chest, {debit.item, Count(purse, debit.item), debit.delta}});
            payment[debit.item] -= debit.delta;
            aPrice += debit.delta;
        }
    }
    if (aPrice)
        return {};
    return payment;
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

std::optional<HolderEdit> RemainingReturn(const HolderEdit& aEdit, const HolderRead& aAfter)
{
    // Skyrim can accept one native list and a script can spend it in the very same call.
    // Continue only a known short submission whose exact result still exists.
    if (!aAfter.handle || aAfter.attempted <= 0)
        return {};
    const auto submitted = aEdit.delta > 0 ? aAfter.attempted : -aAfter.attempted;
    const auto held = Count(aAfter.items, aEdit.item);
    if ((aEdit.delta > 0 ? submitted >= aEdit.delta : submitted <= aEdit.delta) ||
        int64_t{held} - aEdit.before != submitted)
        return {};
    return HolderEdit{aEdit.item, held, aEdit.delta - submitted};
}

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

    const auto till = CountItem(aStock.carried, kGold) + CountItem(aStock.stored, kGold);
    if (till != aPrice.till)
        return Reason::StaleOffer;
    if (aPrice.unit > INT32_MAX / count)
        return Reason::Overflow;
    const auto total = count * aPrice.unit;
    Sale sale;
    if (aSelection.action == HolderActions::Take)
    {
        if (!Withdraw(sale, aStock, item, count))
            return Reason::StaleOffer;
        if (CountItem(aBag, kGold, ItemScope::Spendable) < total)
            return Reason::Insufficient;
        if (Count(aBag, item) > INT32_MAX - count || till > INT32_MAX - total)
            return Reason::Overflow;
        sale.player = StackDebits(aBag, kGold, total);
        for (const auto& debit : sale.player)
            if (!Deposit(sale, aStock, debit.item, -debit.delta))
                return Reason::Overflow;
        sale.player.push_back({item, count});
        return sale;
    }
    if (aSelection.action == HolderActions::Store)
    {
        // 50951 caps the agreed sale at the gold shown in the menu.
        const auto paid = std::min(total, aPrice.till);
        const auto payment = PaySeller(sale, aStock, paid);
        if (Count(aBag, item) < count || !payment)
            return Reason::Insufficient;
        if (CountItem(aBag, kGold) > INT32_MAX - paid || !Deposit(sale, aStock, item, count))
            return Reason::Overflow;
        sale.player.push_back({item, -count});
        for (const auto& [coin, quantity] : *payment)
            sale.player.push_back({coin, quantity});
        return sale;
    }
    return Reason::StaleOffer;
}
} // namespace Coop
