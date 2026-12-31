#include <algorithm>
#include <cmath>
#include <core/rules/Text.h>
#include <limits>
#include <party/rules/Payment.h>
#include <party/rules/Rewards.h>

namespace Coop
{
bool RewardRetry::Retry(uint64_t aNow)
{
    if (++failures >= 3)
        return false;
    next = aNow + 250;
    return true;
}

bool CanRequestSheet(uint64_t aNow, std::optional<uint64_t> aLast)
{
    // Coalesce a burst of refusals without suppressing the next ten-second sample.
    constexpr uint64_t intervalMs = 1000;
    return !aLast || aNow < *aLast || aNow - *aLast >= intervalMs;
}

bool AwaitReward(uint64_t aStarted, uint64_t aNow)
{
    return aNow >= aStarted && aNow - aStarted < 5000;
}

namespace
{
// What an award may say beyond its kind. Every other field stays empty.
struct AwardFields
{
    bool form{}, name{}, amount{};
    int32_t least{}, most{};
};

std::optional<AwardFields> FieldsOf(Award aKind)
{
    using enum Award;
    switch (aKind)
    {
    case AdvanceSkill:
    case ModActorValue:
    case ForceActorValue:
        return AwardFields{.name = true, .amount = true};
    case IncrementSkill:
        return AwardFields{.name = true};
    case IncrementSkillBy:
        return AwardFields{.name = true, .least = 1, .most = 100};
    case AddPerkPoints:
        return AwardFields{.least = 1, .most = 255};
    case Relationship:
        return AwardFields{.form = true, .least = -4, .most = 4};
    case SetFactionRank:
        return AwardFields{.form = true, .least = -128, .most = 127};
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
        return AwardFields{.form = true};
    default:
        return {};
    }
}
} // namespace

bool ValidAward(const StoryReward& aReward)
{
    using enum Award;
    const auto& [kind, form, count, amount, name, verbose] = aReward;
    const auto fields = FieldsOf(kind);
    if (!fields || fields->form != (form != 0) || fields->name == name.empty() || count < fields->least ||
        count > fields->most || (!fields->amount && amount != 0) || IsCreated(form) || !std::isfinite(amount) ||
        !ValidText(name, 128) || (verbose && kind != AddSpell))
        return false;
    switch (kind)
    {
    case AdvanceSkill:
        return amount > 0;
    case Relationship:
        return form != kPlayerBase;
    // A spend or an absolute balance is never a party reward, even in an imported history.
    case ModActorValue:
        return amount > 0 || !Named(name, "dragonsouls");
    case ForceActorValue:
        return !Named(name, "dragonsouls");
    default:
        return true;
    }
}

bool IsRevocation(const StoryReward& aReward)
{
    return aReward.kind == Award::RemovePerk || aReward.kind == Award::RemoveSpell;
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
        return aGift.item == ItemId{} && !aGift.count && !aGift.key && !aGift.dress && ValidAward(*aGift.change);
    return RewardCount(0, aGift).has_value();
}

uint64_t RewardEnd(std::span<const Gift> aHistory, uint64_t aReceived)
{
    // A following item needs the preceding sheet committed before the host credits the bag.
    constexpr uint64_t limit = 64;
    auto end = aReceived;
    while (end < aHistory.size() && end - aReceived < limit && aHistory[end].change)
        ++end;
    return end;
}

bool AcceptReward(uint64_t aThrough, uint64_t aReceived, uint64_t aOffered)
{
    // Reliable delivery can split a batch across frames. Confirm any received prefix.
    return aReceived < aThrough && aThrough <= aOffered;
}

int32_t RewardBalance(const Bag& aBag, const Gift& aGift)
{
    // A story outfit reuses a personal garment, including one just equipped by the player.
    if (aGift.dress)
    {
        for (const auto& [item, count] : aBag)
            if (item.base == aGift.item && !item.HasBinding() && count > 0)
                return 1;
        return 0;
    }
    if (aGift.key)
        return CountItem(aBag, aGift.item) > 0 ? 1 : 0;
    const auto it = aBag.find(StackKey{aGift.item});
    return it == aBag.end() ? 0 : it->second;
}

std::optional<int32_t> RewardCount(int64_t aBefore, const Gift& aGift)
{
    if (aGift.change || aBefore < 0 || aBefore > INT32_MAX || aGift.item == ItemId{} || aGift.count <= 0)
        return {};
    if (aGift.dress && (aGift.key || aGift.count != 1 || aGift.item == kGold || IsCreated(aGift.item)))
        return {};
    if (aGift.key || aGift.dress)
        return std::max(static_cast<int32_t>(aBefore), 1);
    if (aBefore > std::numeric_limits<int32_t>::max() - aGift.count)
        return {};
    return static_cast<int32_t>(aBefore) + aGift.count;
}

// A slow native grant can leave several item credits waiting behind it. Reserve their space
// when accepting another credit, without changing the actual balance used for payments.
int32_t PendingBalance(const Bag& aBag, const Gift& aGift, std::span<const Gift> aHistory, uint64_t aReceived)
{
    auto count = RewardBalance(aBag, aGift);
    if (aGift.key || aGift.dress)
        return count;
    for (auto i = aReceived; i < aHistory.size(); ++i)
    {
        const auto& earlier = aHistory[i];
        if (earlier.item != aGift.item || ((earlier.key || earlier.dress) && RewardBalance(aBag, earlier)))
            continue;
        count = RewardCount(count, earlier).value_or(INT32_MAX);
    }
    return count;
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
