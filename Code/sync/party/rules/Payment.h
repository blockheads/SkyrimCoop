#pragma once
#include <party/PaymentTypes.h>
#include <span>
#include <vector>

namespace Coop
{
[[nodiscard]] int64_t Combined(std::span<const Holding> aHoldings);
[[nodiscard]] std::vector<Holding> Split(int64_t aRequest, std::span<const Holding> aHoldings, Cost aKind,
                                         PlayerId aPicker = {});
[[nodiscard]] Source QuantitySource(const QuantityContext& aContext, ItemId aItem);
} // namespace Coop
