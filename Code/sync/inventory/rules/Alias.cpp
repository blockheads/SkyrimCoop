#include <algorithm>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Take.h>
#include <party/OwnershipTypes.h>

namespace Coop
{
AliasStack PlacedAlias(SubjectId aObject, const StackKey& aItem)
{
    // 12052 can also identify a quest object through its reference handle alone.
    return {aItem.alias == SubjectId{} ? aObject : aItem.alias, aObject, aItem.base};
}

int64_t BoundCount(const Bag& aBag, const StackKey& aItem)
{
    // Pickup can change the worn, ownership or charge data without changing the binding.
    int64_t count{};
    for (const auto& [item, amount] : aBag)
        if (item.base == aItem.base && item.alias == aItem.alias && item.HasBinding())
            count += amount;
    return count;
}

namespace
{
// Only the actual improve operations change the shared list. Wearing, charging or poisoning is local.
bool Improved(const StackKey& aBefore, const StackKey& aAfter)
{
    if (!aAfter.WellFormed() || aAfter.health < aBefore.health || aAfter.enchantment >= ItemId{0xff000000} ||
        std::ranges::any_of(aAfter.effects, [](const auto& effect) { return effect.effect >= ItemId{0xff000000}; }))
        return false;
    auto expected = aBefore;
    expected.health = aAfter.health;
    if (aBefore.enchantment == ItemId{} && aBefore.effects.empty() &&
        (aAfter.enchantment != ItemId{} || !aAfter.effects.empty()))
    {
        if (aAfter.enchantment != ItemId{} && !aAfter.effects.empty())
            return false;
        // The enchanter can name the piece. A name alone never proves an improvement.
        if (!aAfter.name.empty() && aAfter.name.size() <= UINT16_MAX - kPartyMark.size())
            expected.name = aAfter.name;
        expected.enchantment = aAfter.enchantment;
        expected.effects = aAfter.effects;
        expected.enchantCharge = aAfter.enchantCharge;
        expected.charge = aAfter.charge;
        expected.weapon = aAfter.weapon;
        expected.removeOnUnequip = aAfter.removeOnUnequip;
    }
    return expected != aBefore && expected == aAfter;
}
} // namespace

std::optional<AliasEdit> ChangedAlias(const InventoryView& aView, const StackKey& aBefore, const Bag& aNow)
{
    if (aBefore.alias == SubjectId{} || aBefore.base >= ItemId{0xff000000} || !aBefore.WellFormed() ||
        aView.CountStack(aBefore) != 1)
        return {};
    const StackKey* current{};
    bool replaced{};
    for (const auto& [item, count] : aNow)
    {
        if (item.base != aBefore.base || !count)
            continue;
        if (item.alias != aBefore.alias)
            replaced = replaced || count > aView.CountStack(item);
        else if (current || count != 1)
            return {};
        else
            current = &item;
    }
    if (current && Improved(aBefore, *current))
        return AliasEdit{aBefore, *current};
    // A script may have released the alias while leaving the same base in this bag.
    if (!current && !replaced)
        return AliasEdit{aBefore, {}};
    return {};
}

std::optional<AliasEdit> MatchAliasEdit(const Bag& aBag, const AliasEdit& aEdit)
{
    const auto& from = aEdit.before;
    if (!from.WellFormed() || from.alias == SubjectId{} || from.base >= ItemId{0xff000000} ||
        BoundCount(aBag, from) != 1 || (aEdit.after && !Improved(from, *aEdit.after)))
        return {};
    for (const auto& [item, count] : aBag)
        if (count == 1 && item.base == from.base && item.alias == from.alias)
        {
            auto local = from;
            local.worn = item.worn;
            local.wornLeft = item.wornLeft;
            local.cannotWear = item.cannotWear;
            if (local != item || (!aEdit.after && (item.worn || item.wornLeft || item.cannotWear)))
                return {};
            AliasEdit edit{item, aEdit.after};
            if (edit.after)
            {
                edit.after->worn = item.worn;
                edit.after->wornLeft = item.wornLeft;
                edit.after->cannotWear = item.cannotWear;
            }
            return edit;
        }
    return {};
}

std::optional<AliasEdit> LastAlias(const Bag& aBag, ItemId aItem)
{
    const StackKey* last{};
    for (const auto& [item, count] : aBag)
        if (item.base == aItem && count)
        {
            if (last || count != 1 || item.alias == SubjectId{} || item.worn || item.wornLeft || item.cannotWear)
                return {};
            last = &item;
        }
    if (!last)
        return {};
    return AliasEdit{*last, {}};
}

bool CanReportBinding(const Bag& aHost, const Bag& aPlayer, const Amount& aChange)
{
    // A quest flag alone protects the local list from payment, but identifies no shared slot.
    if (aChange.delta <= 0 || aChange.item.alias == SubjectId{})
        return true;
    return BoundCount(aPlayer, aChange.item) + aChange.delta <= BoundCount(aHost, aChange.item);
}

bool NewlyHeld(const AliasStack* apOld, const AliasStack& aList)
{
    // An image already contains the host's physical move. Only a transition needs another original call.
    return aList.inParty && apOld && !apOld->inParty && apOld->stack == aList.stack &&
           apOld->source == aList.source && apOld->item == aList.item;
}

AliasStart DecideAlias(const Taker* apPlayer, const AliasStack* apStack, const AliasTake& aRequest, bool aPending)
{
    if (!Eligible(apPlayer, aRequest.actor) || !apStack || apStack->stack != aRequest.stack ||
        apStack->source != aRequest.source || apStack->inParty)
        return AliasStart::Refuse;
    return aPending ? AliasStart::Queue : AliasStart::Start;
}

bool CanMove(const AliasMove& aMove, const Taker* apPlayer, const Taker* apHost, const AliasStack* apCurrent)
{
    return Eligible(apPlayer, aMove.actor) && apHost && apHost->body == aMove.target && apCurrent &&
           *apCurrent == aMove.list;
}

bool HoldersChanged(const AliasMove& aMove, const std::set<ItemId>& aChanged, std::span<const SubjectId> aAppeared)
{
    const auto& list = aMove.list;
    // A created fill reports a game-local form number. Any appearance can prompt a retry.
    // The port still resolves the exact alias, and an issued host move can only be inspected.
    const bool created = aMove.placed && list.source == aMove.placed->item.alias;
    return aChanged.contains(list.item) || (created && !aAppeared.empty()) ||
           std::ranges::find(aAppeared, list.source) != aAppeared.end();
}

AliasStep ResolveAlias(const AliasWork* apPending, const AliasObservation& aSeen, bool aMirror)
{
    if (!apPending || apPending->move != aSeen.move)
        return AliasStep::Ignore;
    switch (aSeen.access)
    {
    case AliasAccess::ReadersBusy:
        return AliasStep::WaitForReaders;
    case AliasAccess::Unloaded:
        // No call was made. The host can refuse this take. A guest can wait for its source to load.
        return aMirror ? AliasStep::WaitForHolders : AliasStep::Reject;
    case AliasAccess::Cancelled:
        return AliasStep::Reject;
    case AliasAccess::Observed:
        break;
    }
    if (aSeen.atSource == false && aSeen.atTarget == true)
        return AliasStep::Commit;
    // 40533 removes the reference. Its handle can already be gone when the same unique fill is in the bag.
    if (apPending->move.placed && apPending->move.placed->item.alias != SubjectId{} && !aSeen.atSource &&
        aSeen.atTarget == true)
        return AliasStep::Commit;
    if (aSeen.atSource == true && aSeen.atTarget == false)
        return AliasStep::Reject;
    return apPending->operation == AliasOperation::Move ? AliasStep::Inspect : AliasStep::WaitForHolders;
}
} // namespace Coop
