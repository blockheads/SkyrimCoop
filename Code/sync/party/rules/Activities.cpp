#include <party/rules/Activities.h>

namespace Coop
{
bool CanStartTogether(const ActorFacts& aFirst, const ActorFacts& aSecond)
{
    return aFirst.body.actor != aSecond.body.actor && aFirst.alive && aSecond.alive && !aFirst.use && !aSecond.use;
}
} // namespace Coop
