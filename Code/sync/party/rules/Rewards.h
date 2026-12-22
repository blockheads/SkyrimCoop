#pragma once
#include <Values/WorldSave.h>
#include <optional>
#include <party/PaymentTypes.h>

namespace Coop
{
struct RewardRetry
{
    uint64_t next{};
    unsigned failures{};
    // True while another attempt is due. Reset between operations, never retry a queued VM call.
    [[nodiscard]] bool Retry(uint64_t aNow);
};
[[nodiscard]] bool CanRequestSheet(uint64_t aNow, std::optional<uint64_t> aLast);
[[nodiscard]] bool AwaitReward(uint64_t aStarted, uint64_t aNow);
[[nodiscard]] bool ValidAward(const StoryReward& aReward);
[[nodiscard]] bool IsRevocation(const StoryReward& aReward);
[[nodiscard]] bool RevocationPending(const StoryReward& aReward, const CharacterSheet& aSheet);
[[nodiscard]] bool ValidGift(const Gift& aGift);
[[nodiscard]] uint64_t RewardEnd(std::span<const Gift> aHistory, uint64_t aReceived);
[[nodiscard]] bool AcceptReward(uint64_t aThrough, uint64_t aReceived, uint64_t aOffered);
[[nodiscard]] int32_t RewardBalance(const Bag& aBag, const Gift& aGift);
[[nodiscard]] int32_t PendingBalance(const Bag& aBag, const Gift& aGift, std::span<const Gift> aHistory,
                                       uint64_t aReceived);
[[nodiscard]] std::optional<int32_t> RewardCount(int64_t aBefore, const Gift& aGift);
[[nodiscard]] std::optional<std::vector<Holding>> DecideReward(const Gift& aGift, std::span<const Holding> aHoldings);
} // namespace Coop
