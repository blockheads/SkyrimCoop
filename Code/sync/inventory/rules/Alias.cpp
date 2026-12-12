#include <inventory/rules/Alias.h>
#include <inventory/rules/Take.h>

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
