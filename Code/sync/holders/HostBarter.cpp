#include <Messages/HolderMessages.h>
#include <core/Lookup.h>
#include <holders/HostHolders.h>
#include <holders/rules/Stock.h>

namespace Coop
{
// No result means a menu reader still owns the lists. A missing merchant or replaced chest
// invalidates this opening even if the new holder happens to carry identical items.
std::optional<ShopStock> HostHolders::ReadShop(Storefront& aShop, bool aOpening)
{
    auto actor = MerchantRead(aOpening) == StockStep::Restock ? m_pPort->OpenShop(aShop.merchant)
                                                             : m_pPort->Read(aShop.merchant);
    const auto step = CheckMerchant(aShop, actor, aOpening);
    if (step == StockStep::Wait || !actor)
        return {};
    if (step == StockStep::Gone)
        return ShopStock{};
    ShopStock stock{aShop.merchant.id, aShop.view.stock.revision, ShopItems(*actor), actor->vendorChest};
    if (step == StockStep::Ready)
        return stock;
    if (step == StockStep::Prepare)
        aShop.chest = {{SubjectId{stock.chest}}, stock.chest};
    auto chest = step == StockStep::Prepare ? m_pPort->PrepareHolder(aShop.chest) : m_pPort->Read(aShop.chest);
    const auto check = CheckChest(aShop.chest, chest);
    if (check == StockStep::Wait || !chest)
        return {};
    if (check == StockStep::Gone)
        return ShopStock{};
    aShop.chest.handle = chest->handle;
    stock.stored = ShopItems(*chest);
    return stock;
}

void HostHolders::PublishShop(PlayerId aPlayer, Storefront& aShop, ShopStock aStock)
{
    if (aStock != aShop.view.stock)
        aStock.revision = m_out.NewAction();
    aShop.view.stock = std::move(aStock);
    aShop.refresh = false;
    m_out.SendTo(aPlayer, MessageFrom<NotifyShop>(aShop.view));
}

void HostHolders::StockChanged(const Storefront& aShop)
{
    for (auto& [player, other] : m_shops)
        if (SharesStock(aShop, other))
            other.refresh = true;
}

void HostHolders::RefreshShops(const std::set<uint32_t>& aChanged)
{
    for (auto& [player, shop] : m_shops)
    {
        if (!RefreshStock(shop, aChanged.contains(shop.merchant.form), aChanged.contains(shop.chest.form)))
            continue;
        auto stock = ReadShop(shop, false);
        shop.refresh = !stock;
        if (stock && *stock != shop.view.stock)
            PublishShop(player, shop, std::move(*stock));
    }
}

HolderResult HostHolders::Barter(const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                 std::span<const ActorSource> aSources)
{
    const auto& order = m_pending.front();
    const auto sender = order.sender;
    const auto& request = std::get<HolderRequest>(order.request);
    const auto finish = [&](std::optional<Reason> aReason = {}) {
        if (request.move || aReason)
            m_out.SendTo(sender, MessageFrom<NotifyBarter>({request.press, aReason}));
        m_pending.pop_front();
        return HolderResult{};
    };

    const auto target = HostTarget(request.holder, apRole, aSources);
    auto* shop = Find(m_shops, sender);
    const auto step = BeginTrade(aPlayer, request, apRole, target, shop);
    if (step == TradeStep::Ineligible)
        return finish(Reason::Ineligible);
    if (step == TradeStep::Gone || !target)
        return finish(Reason::Gone);
    if (step == TradeStep::Open)
    {
        Close(sender);
        Storefront opening{request.actor, *target, {}, {request.press}};
        auto stock = ReadShop(opening, true);
        const auto check = VerifyTrade(request, opening, stock);
        if (check == TradeStep::Wait || !stock)
            return {true};
        if (check == TradeStep::Gone)
            return finish(Reason::Gone);
        // 24495 can reset the chest without a separate event for each list.
        StockChanged(opening);
        auto& current = m_shops[sender];
        current = std::move(opening);
        PublishShop(sender, current, std::move(*stock));
        return finish();
    }

    if (!shop || !request.move)
        return finish(Reason::Gone);
    auto stock = ReadShop(*shop, false);
    const auto check = VerifyTrade(request, *shop, stock);
    if (check == TradeStep::Wait || !stock)
        return {true};
    if (check == TradeStep::Stale)
    {
        PublishShop(sender, *shop, std::move(*stock));
        return finish(Reason::StaleOffer);
    }
    if (check == TradeStep::Ineligible || !request.barter)
        return finish(Reason::Ineligible);
    auto plan = PlanBarter(*stock, *request.barter, *request.move, aBag);
    if (const auto* reason = std::get_if<Reason>(&plan))
    {
        PublishShop(sender, *shop, std::move(*stock));
        return finish(*reason);
    }

    auto& sale = std::get<Sale>(plan);
    m_missingStock = 0;
    StockChanged(*shop);

    // Nothing goes to a player's ledger until both native legs have crossed. Each verified list
    // has an inverse, including a short withdrawal before a reader or script interrupts the next.
    for (auto& [chest, edit] : sale.writes)
    {
        const auto& holder = chest ? shop->chest : shop->merchant;
        HolderRead before{holder.handle, {}, chest ? stock->stored : stock->carried};
        unsigned writes = 0;
        while (edit.delta)
        {
            auto after = m_pPort->Change(holder, edit);
            const auto progress = ResolveStock(edit, before, after, !m_returns.empty(), ++writes);
            if (progress.step == SaleStep::Wait)
                return {true};
            if (progress.crossed && after)
            {
                edit.before -= progress.crossed;
                edit.delta += progress.crossed;
                m_returns.push_back({holder, {edit.item, edit.before, progress.crossed}});
                before = std::move(*after);
            }
            if (progress.step == SaleStep::Rollback)
                return finish(Reason::TransferFailed);
        }
        Remember(holder, std::move(before));
    }
    HolderResult result;
    if (sale.binding)
    {
        // A quest event cannot be undone. Move this list last and never synthesize a replacement.
        const auto& holder = sale.binding->chest ? shop->chest : shop->merchant;
        result = MoveBinding(sender, holder, sale.binding->move, {}, std::nullopt);
        const auto binding = ResolveSaleBinding(result.waiting, result.amount, !m_returns.empty());
        if (binding == SaleStep::Wait)
            return result;
        if (binding == SaleStep::Rollback)
            return finish(Reason::TransferFailed);
        result.source.reset(); // A barter has no theft or key-discovery leg.
    }
    m_returns.clear();
    finish();
    result.purchase = std::move(sale.player);
    return result;
}

void HostHolders::ReturnStock()
{
    unsigned writes = 0;
    while (const auto index = ReturnIndex(m_returns.size(), writes++))
    {
        auto& [target, edit] = m_returns[*index];
        auto after = m_pPort->Change(target, edit);
        auto plan = ResolveReturn(target, edit, after, m_missingStock);
        m_missingStock = plan.missing;
        if (plan.wait)
            return;
        if (plan.exhausted)
            m_pPort->Exhausted(ProviderWork::StockReturn, target.id.object);
        if (plan.remember && after)
            Remember(target, std::move(*after));
        if (plan.rest)
            edit = std::move(*plan.rest);
        else
            m_returns.pop_back();
    }
}
} // namespace Coop
