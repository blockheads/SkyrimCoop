#pragma once
#include <Values/WorldSave.h>
#include <party/PaymentTypes.h>

namespace Coop
{
[[nodiscard]] int32_t RewardBalance(const Bag& aBag, Gift aGift);
[[nodiscard]] std::optional<int32_t> RewardCount(int64_t aBefore, Gift aGift);
[[nodiscard]] std::optional<std::vector<Holding>> DecideReward(Gift aGift, std::span<const Holding> aHoldings);
} // namespace Coop
