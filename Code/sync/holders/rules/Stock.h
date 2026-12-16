#pragma once
#include <holders/rules/Barter.h>
#include <holders/rules/Orders.h>

namespace Coop
{
enum class StockStep : uint8_t
{
    Wait,
    Gone,
    Read,
    Restock,
    Prepare,
    Ready
};
[[nodiscard]] StockStep MerchantRead(bool aOpening);
[[nodiscard]] StockStep CheckMerchant(const Storefront& aShop, const std::optional<HolderRead>& aActor, bool aOpening);
[[nodiscard]] StockStep CheckChest(const HolderTarget& aChest, const std::optional<HolderRead>& aRead);
[[nodiscard]] bool SharesStock(const Storefront& aShop, const Storefront& aOther);
[[nodiscard]] bool RefreshStock(const Storefront& aShop, bool aMerchantChanged, bool aChestChanged);

enum class TradeStep : uint8_t
{
    Ineligible,
    Gone,
    Open,
    Read,
    Wait,
    Stale,
    Trade
};
[[nodiscard]] TradeStep BeginTrade(const Taker& aPlayer, const HolderRequest& aRequest, const ActorRole* apRole,
                                   const std::optional<HolderTarget>& aTarget, const Storefront* apShop);
[[nodiscard]] TradeStep VerifyTrade(const HolderRequest& aRequest, const Storefront& aShop,
                                    const std::optional<ShopStock>& aStock);
enum class SaleStep : uint8_t
{
    Wait,
    Rollback,
    Write,
    Done
};
struct StockProgress
{
    SaleStep step{};
    int32_t crossed{};
};
[[nodiscard]] StockProgress ResolveStock(const HolderEdit& aEdit, const HolderRead& aBefore,
                                         const std::optional<HolderRead>& aAfter, bool aReturning, unsigned aWrites);
[[nodiscard]] SaleStep ResolveSaleBinding(bool aWaiting, const std::optional<Amount>& aAmount, bool aReturning);
[[nodiscard]] std::optional<size_t> ReturnIndex(size_t aRemaining, unsigned aWrites);
struct StockReturn
{
    bool wait{};
    uint32_t missing{};
    bool exhausted{};
    bool remember{};
    std::optional<HolderEdit> rest;
};
[[nodiscard]] StockReturn ResolveReturn(const HolderTarget& aTarget, const HolderEdit& aEdit,
                                        const std::optional<HolderRead>& aAfter, uint32_t aMissing);
} // namespace Coop
