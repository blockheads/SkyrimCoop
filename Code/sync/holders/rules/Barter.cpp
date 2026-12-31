#include <holders/rules/Barter.h>
#include <holders/rules/Transfer.h>
#include <party/rules/Payment.h>

namespace Coop
{
namespace
{
bool ValidStock(const Bag& aStock)
{
    return std::ranges::all_of(aStock, [](const auto& aRow) {
        if (aRow.first.HasBinding())
            return MovableBinding({aRow.first, aRow.second}) && !aRow.first.quest;
        return aRow.first.WellFormed() && !aRow.first.cannotWear && aRow.second > 0;
    });
}

// Buy from the actual holders. A sale and the customer's payment go to the vendor chest when present.
bool Withdraw(Sale& aSale, const ShopStock& aStock, const StackKey& aItem, int32_t aCount)
{
    for (const bool chest : {false, true})
    {
        const auto count = CountStack(chest ? aStock.stored : aStock.carried, aItem);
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
            aSale.writes.push_back({chest, {debit.item, CountStack(purse, debit.item), debit.delta}});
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
    const auto held = CountStack(aStock.chest ? aStock.stored : aStock.carried, aItem);
    if (held > INT32_MAX - aCount)
        return false;
    if (aCount)
        aSale.writes.push_back({aStock.chest != 0, {aItem, held, aCount}});
    return true;
}

// A quest's own item is one original. It moves whole, and only its seller may hold it.
std::optional<BoundSale> PlanBound(const ShopStock& aStock, const HolderMove& aSelection, const Bag& aBag)
{
    const auto& [item, count] = aSelection.stack;
    const auto originals = [&](const Bag& aRows) {
        return std::ranges::count_if(
            aRows, [&](const auto& aRow) { return aRow.second > 0 && aRow.first.alias == item.alias; });
    };
    const bool store = aSelection.action.store;
    const bool inChest = CountStack(aStock.stored, item) == count;
    const bool offered = store ? CountStack(aBag, item) == count : inChest || CountStack(aStock.carried, item) == count;
    auto seller = originals(aStock.carried) + originals(aStock.stored), buyer = originals(aBag);
    if (store)
        std::swap(seller, buyer);
    if (!offered || seller != 1 || buyer)
        return {};
    return BoundSale{store ? aStock.chest != 0 : inChest, {{store, HolderReason::Sale}, aSelection.stack}};
}

std::variant<Sale, Reason> Buy(Sale aSale, const ShopStock& aStock, const BarterPrice& aPrice, const Amount& aStack,
                               const Bag& aBag, bool aLoose)
{
    const auto& [item, count] = aStack;
    const auto total = count * aPrice.unit;
    const bool counted = !aSale.binding && !aLoose;
    if (counted && !Withdraw(aSale, aStock, item, count))
        return Reason::StaleOffer;
    if (CountItem(aBag, kGold, ItemScope::Spendable) < total)
        return Reason::Insufficient;
    if (CountStack(aBag, item) > INT32_MAX - count || aPrice.till > INT32_MAX - total)
        return Reason::Overflow;
    aSale.player = StackDebits(aBag, kGold, total);
    for (const auto& debit : aSale.player)
        if (!Deposit(aSale, aStock, debit.item, -debit.delta))
            return Reason::Overflow;
    if (counted)
        aSale.player.push_back({item, count});
    return aSale;
}

std::variant<Sale, Reason> Sell(Sale aSale, const ShopStock& aStock, const BarterPrice& aPrice, const Amount& aStack,
                                const Bag& aBag)
{
    const auto& [item, count] = aStack;
    // 50951 caps the agreed sale at the gold shown in the menu.
    const auto paid = std::min(count * aPrice.unit, aPrice.till);
    const auto payment = PaySeller(aSale, aStock, paid);
    if (CountStack(aBag, item) < count || !payment)
        return Reason::Insufficient;
    if (CountItem(aBag, kGold) > INT32_MAX - paid || (!aSale.binding && !Deposit(aSale, aStock, item, count)))
        return Reason::Overflow;
    if (!aSale.binding)
        aSale.player.push_back({item, -count});
    for (const auto& [coin, quantity] : *payment)
        aSale.player.push_back({coin, quantity});
    return aSale;
}
} // namespace

std::optional<HolderEdit> RemainingReturn(const HolderEdit& aEdit, const HolderRead& aAfter)
{
    // Skyrim can accept one native list and a script can spend it in the very same call.
    // Continue only a known short submission whose exact result still exists.
    if (!aAfter.handle || aAfter.attempted <= 0)
        return {};
    const auto submitted = aEdit.delta > 0 ? aAfter.attempted : -aAfter.attempted;
    const auto held = CountStack(aAfter.items, aEdit.item);
    if ((aEdit.delta > 0 ? submitted >= aEdit.delta : submitted <= aEdit.delta) ||
        int64_t{held} - aEdit.before != submitted)
        return {};
    return HolderEdit{aEdit.item, held, aEdit.delta - submitted};
}

Bag ShopItems(const HolderRead& aRead)
{
    Bag stock = aRead.items;
    for (const auto& stack : aRead.bindings)
        if (MovableBinding(stack) && !stack.item.quest)
            stock[stack.item] = stack.count;
    return stock;
}

bool ValidShop(const ShopStock& aStock)
{
    return aStock.merchant.object != SubjectId{} && aStock.merchant.life != LifeId{} &&
           aStock.merchant.birth == ActionId{} && aStock.revision != ActionId{} && aStock.chest != kPlayerRef &&
           !IsCreated(aStock.chest) && (aStock.chest || aStock.stored.empty()) && ValidStock(aStock.carried) &&
           ValidStock(aStock.stored);
}

std::variant<Sale, Reason> PlanBarter(const ShopStock& aStock, BarterPrice aPrice, const HolderMove& aSelection,
                                      const Bag& aBag, const Quantity* apLoose)
{
    auto [item, count] = aSelection.stack;
    const auto action = aSelection.action;
    if (!ValidShop(aStock) || aPrice.revision != aStock.revision || count <= 0 || aPrice.unit < 0 ||
        !item.WellFormed() || item.base == kGold || item.quest)
        return Reason::StaleOffer;
    // A row can start with a worn list even when it includes spares. Change only the
    // equipment flags and require the whole selection in otherwise identical free lists.
    if (item.worn || item.wornLeft)
    {
        if (action != HolderActions::Store || item.HasBinding() || item.cannotWear || CountStack(aBag, item) <= 0)
            return Reason::StaleOffer;
        item.worn = item.wornLeft = false;
        if (CountStack(aBag, item) < count)
            return Reason::Equipped;
    }
    if ((item.RequiresActorState() && !MovableBinding(aSelection.stack)) ||
        CountItem(aStock.carried, kGold) + CountItem(aStock.stored, kGold) != aPrice.till)
        return Reason::StaleOffer;
    if (aPrice.unit > INT32_MAX / count)
        return Reason::Overflow;
    // A loose item is bought whole, and never sold or bound.
    if (apLoose && (*apLoose != aSelection.stack || action != HolderActions::Take || item.HasBinding()))
        return Reason::StaleOffer;
    Sale sale;
    if (item.HasBinding())
    {
        sale.binding = PlanBound(aStock, aSelection, aBag);
        if (!sale.binding)
            return Reason::StaleOffer;
    }
    if (action == HolderActions::Take)
        return Buy(std::move(sale), aStock, aPrice, {item, count}, aBag, apLoose != nullptr);
    if (action == HolderActions::Store)
        return Sell(std::move(sale), aStock, aPrice, {item, count}, aBag);
    return Reason::StaleOffer;
}
} // namespace Coop
