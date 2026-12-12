#pragma once
#include <Values/WorldSave.h>
#include <party/PaymentTypes.h>

namespace Coop
{
[[nodiscard]] std::optional<int32_t> RewardCount(int32_t aBefore, Gift aGift);
[[nodiscard]] std::optional<std::vector<Holding>> DecideReward(Gift aGift, std::span<const Holding> aHoldings);
} // namespace Coop
