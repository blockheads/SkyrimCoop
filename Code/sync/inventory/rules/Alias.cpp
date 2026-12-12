#include <inventory/rules/Alias.h>
#include <inventory/rules/Take.h>

namespace Coop
{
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

AliasStep ResolveAlias(const AliasWork* apPending, const AliasObservation& aSeen)
{
    if (!apPending || apPending->move != aSeen.move)
        return AliasStep::Ignore;
    switch (aSeen.access)
    {
    case AliasAccess::ReadersBusy:
        return AliasStep::WaitForReaders;
    case AliasAccess::Cancelled:
        return AliasStep::Reject;
    case AliasAccess::Observed:
        break;
    }
    if (aSeen.atSource == false && aSeen.atTarget == true)
        return AliasStep::Commit;
    if (aSeen.atSource == true && aSeen.atTarget == false)
        return AliasStep::Reject;
    return apPending->operation == AliasOperation::Move ? AliasStep::Inspect : AliasStep::WaitForHolders;
}
} // namespace Coop
