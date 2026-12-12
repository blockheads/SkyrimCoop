#include <algorithm>
#include <limits>
#include <party/rules/Payment.h>
#include <party/rules/Rewards.h>

namespace Coop
{
int32_t RewardBalance(const Bag& aBag, Gift aGift)
{
    // Any version satisfies a key grant. Other rewards add to the plain stack only.
    if (aGift.key)
        return CountItem(aBag, aGift.item) > 0 ? 1 : 0;
    const auto it = aBag.find(StackKey{aGift.item});
    return it == aBag.end() ? 0 : it->second;
}

std::optional<int32_t> RewardCount(int64_t aBefore, Gift aGift)
{
    if (aBefore < 0 || aBefore > INT32_MAX || aGift.item == ItemId{} || aGift.count <= 0)
        return {};
    if (aGift.key)
        return std::max(static_cast<int32_t>(aBefore), 1);
    if (aBefore > std::numeric_limits<int32_t>::max() - aGift.count)
        return {};
    return static_cast<int32_t>(aBefore) + aGift.count;
}

// Count everyone, including players mid-transfer. A key already held still advances story progress.
std::optional<std::vector<Holding>> DecideReward(Gift aGift, std::span<const Holding> aHoldings)
{
    if (aHoldings.empty())
        return {};
    std::vector<Holding> credits;
    credits.reserve(aHoldings.size());
    for (const auto& [player, before] : aHoldings)
    {
        const auto after = RewardCount(before, aGift);
        if (!after)
            return {};
        credits.push_back({player, *after - before});
    }
    return credits;
}
} // namespace Coop
