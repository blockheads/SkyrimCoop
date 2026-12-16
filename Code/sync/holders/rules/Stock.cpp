#include <holders/rules/Stock.h>

namespace Coop
{
StockStep MerchantRead(bool aOpening)
{
    return aOpening ? StockStep::Restock : StockStep::Read;
}

StockStep CheckMerchant(const Storefront& aShop, const std::optional<HolderRead>& aActor, bool aOpening)
{
    if (!aActor)
        return StockStep::Wait;
    if (!aActor->handle || aActor->handle != aShop.merchant.handle)
        return StockStep::Gone;
    if (!aActor->vendorChest)
        return aShop.chest.form ? StockStep::Gone : StockStep::Ready;
    if (aOpening)
        return StockStep::Prepare;
    return aActor->vendorChest == aShop.chest.form ? StockStep::Read : StockStep::Gone;
}

StockStep CheckChest(const HolderTarget& aChest, const std::optional<HolderRead>& aRead)
{
    if (!aRead)
        return StockStep::Wait;
    if (!aRead->handle || (aChest.handle && aChest.handle != aRead->handle))
        return StockStep::Gone;
    return StockStep::Ready;
}

bool SharesStock(const Storefront& aShop, const Storefront& aOther)
{
    return aOther.merchant.id == aShop.merchant.id || (aShop.chest.form && aShop.chest.form == aOther.chest.form);
}

bool RefreshStock(const Storefront& aShop, bool aMerchantChanged, bool aChestChanged)
{
    return aShop.refresh || aMerchantChanged || aChestChanged;
}

TradeStep BeginTrade(const Taker& aPlayer, const HolderRequest& aRequest, const ActorRole* apRole,
                     const std::optional<HolderTarget>& aTarget, const Storefront* apShop)
{
    if (!CanUseHolder(aPlayer, aRequest) || !apRole || !apRole->alive)
        return TradeStep::Ineligible;
    if (!aTarget)
        return TradeStep::Gone;
    if (!aRequest.move)
        return TradeStep::Open;
    return apShop && apShop->customer == aRequest.actor && SameMenu(*aTarget, apShop->merchant) ? TradeStep::Read
                                                                                                : TradeStep::Gone;
}

TradeStep VerifyTrade(const HolderRequest& aRequest, const Storefront& aShop, const std::optional<ShopStock>& aStock)
{
    if (!aStock)
        return TradeStep::Wait;
    if (!aRequest.move)
        return aStock->merchant == aRequest.holder ? TradeStep::Open : TradeStep::Gone;
    if (*aStock != aShop.view.stock)
        return TradeStep::Stale;
    return aRequest.barter ? TradeStep::Trade : TradeStep::Ineligible;
}

StockProgress ResolveStock(const HolderEdit& aEdit, const HolderRead& aBefore, const std::optional<HolderRead>& aAfter,
                           bool aReturning, unsigned aWrites)
{
    if (!aAfter)
        return {aReturning ? SaleStep::Rollback : SaleStep::Wait};
    const auto crossed = ObservedMove(aEdit, aBefore, *aAfter);
    if (!crossed)
        return {SaleStep::Rollback};
    if (aEdit.delta + crossed == 0)
        return {SaleStep::Done, crossed};
    return {aWrites < 64 ? SaleStep::Write : SaleStep::Rollback, crossed};
}

SaleStep ResolveSaleBinding(bool aWaiting, const std::optional<Amount>& aAmount, bool aReturning)
{
    if (aWaiting && !aReturning)
        return SaleStep::Wait;
    // Binding success completes a purchase. It is never a theft or a key discovery.
    return aAmount ? SaleStep::Done : SaleStep::Rollback;
}

std::optional<size_t> ReturnIndex(size_t aRemaining, unsigned aWrites)
{
    if (!aRemaining || aWrites >= 64)
        return {};
    return aRemaining - 1;
}

StockReturn ResolveReturn(const HolderTarget& aTarget, const HolderEdit& aEdit, const std::optional<HolderRead>& aAfter,
                          uint32_t aMissing)
{
    if (!aAfter)
        return {true, aMissing};
    const bool missing = !aAfter->handle && !aAfter->attempted;
    if (missing && ++aMissing < kProviderAttempts)
        return {true, aMissing};
    if (aAfter->handle == aTarget.handle)
        return {false, aMissing, missing, true, RemainingReturn(aEdit, *aAfter)};
    return {false, aMissing, missing};
}
} // namespace Coop
