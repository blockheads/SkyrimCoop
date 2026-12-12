#include <algorithm>
#include <cmath>
#include <limits>
#include <party/rules/Payment.h>
#include <party/rules/Rewards.h>

namespace Coop
{
bool ValidAward(const StoryReward& aReward)
{
    using enum Award;
    const auto& [kind, form, count, amount, name, verbose] = aReward;
    if (form >= 0xff000000 || !std::isfinite(amount) || name.size() > 128 || name.find('\0') != std::string::npos ||
        (verbose && kind != AddSpell))
        return false;
    switch (kind)
    {
    case AdvanceSkill:
    case ModActorValue:
    case ForceActorValue:
        return !name.empty() && !form && !count && (kind != AdvanceSkill || amount > 0);
    case IncrementSkill:
        return !name.empty() && !form && !count && amount == 0;
    case IncrementSkillBy:
        return !name.empty() && !form && count > 0 && count <= 100 && amount == 0;
    case AddPerkPoints:
        return name.empty() && !form && count > 0 && count <= 255 && amount == 0;
    case Relationship:
        return form && form != 7 && name.empty() && count >= -4 && count <= 4 && amount == 0;
    case SetFactionRank:
        return form && name.empty() && count >= -128 && count <= 127 && amount == 0;
    case AddPerk:
    case RemovePerk:
    case TeachWord:
    case UnlockWord:
    case AddSpell:
    case RemoveSpell:
    case AddShout:
    case RemoveShout:
    case AddToFaction:
    case RemoveFromFaction:
        return form && name.empty() && !count && amount == 0;
    default:
        return false;
    }
}

bool RevocationPending(const StoryReward& aReward, const CharacterSheet& aSheet)
{
    // RemovePerk and RemoveSpell can queue removal after the Papyrus call has returned.
    return (aReward.kind == Award::RemovePerk && aSheet.perks.contains(aReward.form)) ||
           (aReward.kind == Award::RemoveSpell &&
            std::ranges::find(aSheet.spells, aReward.form) != aSheet.spells.end());
}

bool ValidGift(const Gift& aGift)
{
    if (aGift.change)
        return aGift.item == ItemId{} && !aGift.count && !aGift.key && ValidAward(*aGift.change);
    return RewardCount(0, aGift).has_value();
}

bool AcceptReward(uint64_t aThrough, uint64_t aReceived, bool aSent, std::span<const Gift> aHistory)
{
    return aSent && aReceived < aHistory.size() && aThrough == aReceived + 1 && aHistory[aReceived].change.has_value();
}

int32_t RewardBalance(const Bag& aBag, const Gift& aGift)
{
    // Any version satisfies a key grant. Other rewards add to the plain stack only.
    if (aGift.key)
        return CountItem(aBag, aGift.item) > 0 ? 1 : 0;
    const auto it = aBag.find(StackKey{aGift.item});
    return it == aBag.end() ? 0 : it->second;
}

std::optional<int32_t> RewardCount(int64_t aBefore, const Gift& aGift)
{
    if (aGift.change || aBefore < 0 || aBefore > INT32_MAX || aGift.item == ItemId{} || aGift.count <= 0)
        return {};
    if (aGift.key)
        return std::max(static_cast<int32_t>(aBefore), 1);
    if (aBefore > std::numeric_limits<int32_t>::max() - aGift.count)
        return {};
    return static_cast<int32_t>(aBefore) + aGift.count;
}

// Count everyone, including players mid-transfer. A key already held still advances story progress.
std::optional<std::vector<Holding>> DecideReward(const Gift& aGift, std::span<const Holding> aHoldings)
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
