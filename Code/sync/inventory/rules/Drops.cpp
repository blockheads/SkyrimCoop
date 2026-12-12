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

bool MatchesDrop(const Amount& aLoss, const Quantity& aStack)
{
    return aStack.count > 0 && aStack.count <= INT16_MAX && aLoss.delta <= -aStack.count &&
           !aStack.item.RequiresActorState() && aStack.item.WellFormed() && OffBody(aLoss.item) == aStack.item;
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
