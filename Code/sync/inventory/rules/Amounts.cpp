#include <algorithm>
#include <inventory/rules/Amounts.h>

namespace Coop
{
std::optional<Adjustment> DecideReport(const Taker* apPlayer, const Report& aReport, uint64_t aLast, int32_t aCount)
{
    const auto delta = aReport.amount.delta;
    // The change already happened to this character. A respawn doesn't replace its bag.
    if (!apPlayer || apPlayer->body.actor != aReport.actor.actor || aReport.change <= aLast ||
        !aReport.amount.item.WellFormed() || !delta || delta == INT32_MIN)
        return {};
    const auto accepted = std::clamp(delta, -aCount, INT32_MAX - aCount);
    return Adjustment{accepted, accepted - delta};
}

std::optional<Tuition> TrainerPayment(PlayerId aPlayer, PlayerId aHost, const Report& aReport, int32_t aAccepted)
{
    // 52667 already put a host student's gold in the real trainer. A guest paid its copy.
    if (aPlayer == aHost || !aReport.trainer || aReport.trainer->life == LifeId{} ||
        aReport.trainer->actor == SubjectId{} || aReport.drop || aReport.amount.item.base != kGold ||
        aReport.amount.item.RequiresActorState() || aAccepted >= 0 || aAccepted == INT32_MIN)
        return {};
    return Tuition{*aReport.trainer, -aAccepted, aReport.amount.item};
}

std::optional<int64_t> ApplyAmount(int64_t aTotal, int32_t aDelta)
{
    if ((aDelta > 0 && aTotal > INT64_MAX - aDelta) || (aDelta < 0 && aTotal < INT64_MIN - aDelta))
        return {};
    return aTotal + aDelta;
}

int32_t Missing(int64_t aDesired, int32_t aObserved)
{
    return static_cast<int32_t>(std::clamp<int64_t>(aDesired, 0, INT32_MAX)) - aObserved;
}

std::vector<Amount> StackChanges(const Bag& aBefore, const Bag& aAfter)
{
    std::vector<Amount> changes;
    // The host checks the number of copies of an alias on each report. Release the old key first
    // even when the new key is already in the view at zero and sorts before it (e.g. unequipping).
    for (const auto& [key, count] : aBefore)
    {
        const auto current = aAfter.find(key);
        const auto delta = (current == aAfter.end() ? 0 : current->second) - count;
        if (delta < 0)
            changes.push_back({key, delta});
    }
    for (const auto& [key, count] : aAfter)
    {
        const auto old = aBefore.find(key);
        const auto delta = count - (old == aBefore.end() ? 0 : old->second);
        if (delta > 0)
            changes.push_back({key, delta});
    }
    return changes;
}

std::vector<Amount> LocalChanges(const InventoryView& aView, const std::map<StackKey, PendingAdjustment>& aPending,
                                 ItemId aBase, const Bag& aCurrent)
{
    Bag expected;
    for (const auto& [item, count] : aView.amounts)
    {
        if (aBase != ItemId{} && item.base != aBase)
            continue;
        const auto pending = aPending.find(item);
        // A local spend can cross an incoming amount. Compare to what the player had before the host edit.
        const auto before = pending == aPending.end() ? std::optional{count} : pending->second.before;
        if (before)
            expected[item] = static_cast<int32_t>(std::clamp<int64_t>(*before, 0, INT32_MAX));
        else if (aCurrent.contains(item))
            expected[item] = aCurrent.at(item);
    }
    return StackChanges(expected, aCurrent);
}

std::optional<Quantity> StoryClothes(const Bag& aBag, ItemId aBase)
{
    std::optional<Quantity> held;
    for (const auto& [stack, count] : aBag)
    {
        if (stack.base != aBase || count <= 0 || stack.HasBinding())
            continue;
        if (stack.worn || stack.wornLeft)
            return {};
        if (!stack.cannotWear && (!held || stack == StackKey{aBase}))
            held = Quantity{stack, count};
    }
    return held;
}

FollowUp AfterAdjust(int64_t aDesired, std::optional<int32_t> aBefore, int32_t aSent)
{
    if (!aBefore)
        return FollowUp::Wait;
    if (Missing(aDesired, *aBefore) == aSent)
        return FollowUp::Done;
    return aSent ? FollowUp::Next : FollowUp::Wait;
}
} // namespace Coop
