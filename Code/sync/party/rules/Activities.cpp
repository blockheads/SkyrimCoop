#include <party/rules/Activities.h>

namespace Coop
{
bool CanStartTogether(const ActorFacts& aFirst, const ActorFacts& aSecond)
{
    return aFirst.body.actor != aSecond.body.actor && aFirst.alive && aSecond.alive && !aFirst.use && !aSecond.use;
}

bool CanClaimTogether(const ActorFacts& aFirst, const ActorFacts& aSecond,
                      std::optional<Claim> aFirstUse, std::optional<Claim> aSecondUse, ActionId aAction)
{
    return CanStartTogether(aFirst, aSecond) && !aFirstUse && !aSecondUse && CanClaim(aAction);
}

bool CanClaim(ActionId aAction)
{
    return aAction != ActionId{};
}
} // namespace Coop
