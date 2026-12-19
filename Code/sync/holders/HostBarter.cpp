#include <Messages/HolderMessages.h>
#include <core/Lookup.h>
#include <holders/HostHolders.h>
#include <holders/rules/Barter.h>

namespace Coop
{
// No result means a menu reader still owns the lists. A missing merchant or replaced chest
// invalidates this opening even if the new holder happens to carry identical items.
std::optional<ShopStock> HostHolders::ReadShop(Storefront& aShop, bool aOpening)
{
    auto actor = aOpening ? m_pPort->OpenShop(aShop.merchant) : m_pPort->Read(aShop.merchant);
    if (!actor)
        return {};
    if (!actor->handle || actor->handle != aShop.merchant.handle)
        return ShopStock{};
    ShopStock stock{aShop.merchant.id, aShop.view.stock.revision, ShopItems(*actor), actor->vendorChest};
    if (!stock.chest)
        return aShop.chest.form ? ShopStock{} : stock;
    if (aOpening)
        aShop.chest = {{SubjectId{stock.chest}}, stock.chest};
    if (aShop.chest.form != stock.chest)
        return ShopStock{};
    // A faction already stamped today may still point to an untouched chest.
    auto chest = aOpening ? m_pPort->PrepareHolder(aShop.chest) : m_pPort->Read(aShop.chest);
    if (!chest)
        return {};
    if (!chest->handle || (aShop.chest.handle && aShop.chest.handle != chest->handle))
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
        if (other.merchant.id == aShop.merchant.id || (aShop.chest.form && aShop.chest.form == other.chest.form))
            other.refresh = true;
}

void HostHolders::RefreshShops(const std::set<uint32_t>& aChanged)
{
    for (auto& [player, shop] : m_shops)
    {
        if (!shop.refresh && !aChanged.contains(shop.merchant.form) && !aChanged.contains(shop.chest.form))
            continue;
        auto stock = ReadShop(shop, false);
        shop.refresh = !stock;
        if (stock && *stock != shop.view.stock)
            PublishShop(player, shop, std::move(*stock));
    }
}

HolderResult HostHolders::Barter(const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                 std::span<const ActorSource> aSources, const ShopFloor& aFloor)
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

    if (!CanUseHolder(aPlayer, request) || !apRole || !apRole->alive)
        return finish(Reason::Ineligible);
    const auto target = HostTarget(request.holder, apRole, aSources);
    if (!target)
        return finish(Reason::Gone);
    if (!request.move)
    {
        Close(sender);
        Storefront shop{request.actor, *target, {}, {request.press}};
        auto stock = ReadShop(shop, true);
        if (!stock)
            return {true};
        if (stock->merchant != request.holder)
            return finish(Reason::Gone);
        // 24495 can reset the chest without a separate event for each list.
        StockChanged(shop);
        auto& current = m_shops[sender];
        current = std::move(shop);
        PublishShop(sender, current, std::move(*stock));
        return finish();
    }

    auto* shop = Find(m_shops, sender);
    if (!shop || shop->customer != request.actor || !SameMenu(*target, shop->merchant))
        return finish(Reason::Gone);
    auto stock = ReadShop(*shop, false);
    if (!stock)
        return {true};
    if (*stock != shop->view.stock)
    {
        PublishShop(sender, *shop, std::move(*stock));
        return finish(Reason::StaleOffer);
    }
    if (!request.barter)
        return finish(Reason::Ineligible);
    const auto goods = request.barter->goods;
    std::optional<Quantity> loose;
    if (goods != SubjectId{} && m_pPort->Sells(shop->merchant, goods))
        loose = aFloor.offered(goods);
    if (goods != SubjectId{} && !loose)
    {
        PublishShop(sender, *shop, std::move(*stock));
        return finish(Reason::StaleOffer);
    }
    auto plan = PlanBarter(*stock, *request.barter, *request.move, aBag, loose ? &*loose : nullptr);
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
        for (int n = 0; n < 64 && edit.delta; ++n)
        {
            auto after = m_pPort->Change(holder, edit);
            if (!after && m_returns.empty())
                return {true};
            if (!after)
                break;
            const auto crossed = ObservedMove(edit, before, *after);
            if (!crossed)
                break;
            edit.before -= crossed;
            edit.delta += crossed;
            m_returns.push_back({holder, {edit.item, edit.before, crossed}});
            before = std::move(*after);
        }
        if (edit.delta)
            return finish(Reason::TransferFailed);
        Remember(holder, std::move(before));
    }
    HolderResult result;
    // Paying can run scripts. Sell only what is still for sale, else m_returns takes the gold back out.
    if (loose && (!m_pPort->Sells(shop->merchant, goods) || aFloor.offered(goods) != loose ||
                  !aFloor.take(goods, *loose)))
        return finish(Reason::TransferFailed);
    if (sale.binding)
    {
        // A quest event cannot be undone. Move this list last and never synthesize a replacement.
        const auto& holder = sale.binding->chest ? shop->chest : shop->merchant;
        result = MoveBinding(sender, holder, sale.binding->move, {}, std::nullopt);
        if (result.waiting && m_returns.empty())
            return result;
        if (!result.amount)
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
    for (int n = 0; n < 64 && !m_returns.empty(); ++n)
    {
        auto& [target, edit] = m_returns.back();
        auto after = m_pPort->Change(target, edit);
        if (!after)
            return;
        // A customer can leave while the handle is unavailable. Keep the original handle and
        // expected count. A permanent loss cannot hold the party's save indefinitely.
        if (!after->handle && !after->attempted)
        {
            if (++m_missingStock < kProviderAttempts)
                return;
            m_pPort->Exhausted(ProviderWork::StockReturn, target.id.object);
        }
        std::optional<HolderEdit> rest;
        if (after->handle == target.handle)
        {
            rest = RemainingReturn(edit, *after);
            Remember(target, std::move(*after));
        }
        if (rest)
            edit = std::move(*rest);
        else
            m_returns.pop_back();
    }
}
} // namespace Coop
