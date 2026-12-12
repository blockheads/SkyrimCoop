#include <algorithm>
#include <limits>
#include <party/rules/Rewards.h>

namespace Coop
{
std::optional<int32_t> RewardCount(int32_t aBefore, Gift aGift)
{
    if (aBefore < 0 || aGift.item == ItemId{} || aGift.count <= 0)
        return {};
    if (aGift.key)
        return std::max(aBefore, 1);
    if (aBefore > std::numeric_limits<int32_t>::max() - aGift.count)
        return {};
    return aBefore + aGift.count;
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
