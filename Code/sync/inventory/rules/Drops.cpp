#include <inventory/rules/Drops.h>
#include <inventory/rules/Take.h>

namespace Coop
{
namespace
{
StackKey OffBody(StackKey aStack)
{
    aStack.worn = false;
    aStack.wornLeft = false;
    return aStack;
}
} // namespace

bool Droppable(const Quantity& aStack)
{
    const auto& item = aStack.item;
    if (!item.WellFormed() || item.quest || item.cannotWear || item.worn || item.wornLeft ||
        aStack.count <= 0 || aStack.count > INT16_MAX)
        return false;
    // A bound drop needs the existing, unique list. Never create a fresh quest item from a base.
    return !item.HasBinding() || (aStack.count == 1 && item.base < ItemId{0xff000000} && item.base != kGold);
}

bool SameDropSpace(const DropSite& aSite, uint32_t aCell, uint32_t aWorld)
{
    return aSite.WellFormed() && (aSite.world ? aSite.world == aWorld : !aWorld && aSite.cell == aCell);
}

bool MatchesDrop(const Amount& aLoss, const Quantity& aStack)
{
    return Droppable(aStack) && aLoss.delta <= -aStack.count && OffBody(aLoss.item) == aStack.item;
}

std::optional<Quantity> ApproveDrop(const Taker* apPlayer, const Report& aReport, int32_t aAccepted)
{
    if (!Eligible(apPlayer, aReport.actor) || aReport.trainer || !aReport.drop || !aReport.drop->WellFormed() ||
        aAccepted >= 0 || aAccepted < -INT16_MAX || aAccepted != aReport.amount.delta)
        return {};
    Quantity stack{OffBody(aReport.amount.item), -aAccepted};
    if (!MatchesDrop(aReport.amount, stack))
        return {};
    return stack;
}

SubjectId DropId(ActionId aAction)
{
    // Placed ids have no high word. Alias ids have a plugin quest in that word, never FF.
    return SubjectId{0xff00000000000000ULL | static_cast<uint64_t>(aAction)};
}
} // namespace Coop
