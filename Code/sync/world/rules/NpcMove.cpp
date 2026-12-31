#include <algorithm>
#include <cmath>
#include <world/rules/NpcMove.h>

namespace Coop
{
bool MayMoveNpc(PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor, const NpcMove& aMove)
{
    if (aMove.target == ActorLife{})
    {
        if (!IsFileForm(aMove.marker) || aMove.marker == kPlayerRef)
            return false;
    }
    else if (aMove.marker || aMove.target == aMove.actor || !aMove.target.WellFormed())
        return false;
    return aPlayer.PlayedBy(aSender, aMove.player) && !aActor.player && aActor.alive && !aActor.use &&
           aActor.body == aMove.actor &&
           std::ranges::all_of(aMove.offset, [](float value) { return std::abs(value) <= 32768.f; });
}
} // namespace Coop
