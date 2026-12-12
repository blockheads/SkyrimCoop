#pragma once
#include <Values/WorldSave.h>
#include <party/PaymentTypes.h>

namespace Coop
{
[[nodiscard]] bool ValidAward(const StoryReward& aReward);
[[nodiscard]] bool RevocationPending(const StoryReward& aReward, const CharacterSheet& aSheet);
[[nodiscard]] bool ValidGift(const Gift& aGift);
[[nodiscard]] bool AcceptReward(uint64_t aThrough, uint64_t aReceived, bool aSent, std::span<const Gift> aHistory);
[[nodiscard]] int32_t RewardBalance(const Bag& aBag, const Gift& aGift);
[[nodiscard]] int32_t PendingBalance(const Bag& aBag, const Gift& aGift, std::span<const Gift> aHistory,
                                       uint64_t aReceived);
[[nodiscard]] std::optional<int32_t> RewardCount(int64_t aBefore, const Gift& aGift);
[[nodiscard]] std::optional<std::vector<Holding>> DecideReward(const Gift& aGift, std::span<const Holding> aHoldings);
} // namespace Coop
