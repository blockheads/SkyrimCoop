#pragma once
#include <Values/Holdings.h>
#include <party/PaymentTypes.h>
#include <span>
#include <vector>

namespace Coop
{
enum class ItemScope : uint8_t
{
    Owned,
    Spendable
};
// Papyrus takes a signed integer. Count only observed items in either direction.
[[nodiscard]] int32_t AddGiftValue(int32_t aTotal, int32_t aUnit, int32_t aMoved = 1);
[[nodiscard]] int64_t CountItem(const Bag& aBag, ItemId aItem, ItemScope aScope = ItemScope::Owned);
[[nodiscard]] std::vector<Amount> StackDebits(const Bag& aBag, ItemId aItem, int64_t aCount);
[[nodiscard]] int64_t Combined(std::span<const Holding> aHoldings);
[[nodiscard]] std::vector<Holding> Split(int64_t aRequest, std::span<const Holding> aHoldings, Cost aKind,
                                         PlayerId aPicker = {});
[[nodiscard]] Source QuantitySource(const QuantityContext& aContext, ItemId aItem);
} // namespace Coop
