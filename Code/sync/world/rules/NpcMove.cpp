#include <algorithm>
#include <cmath>
#include <world/rules/NpcMove.h>

namespace Coop
{
bool MayMoveNpc(PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor, const NpcMove& aMove)
{
    return aPlayer.player && aPlayer.alive && aPlayer.owner == aSender && aPlayer.body == aMove.player &&
           !aActor.player && aActor.alive && !aActor.use && aActor.body == aMove.actor && aMove.marker &&
           aMove.marker < 0xff000000 && std::ranges::all_of(aMove.offset, [](float value) {
               return std::isfinite(value) && std::abs(value) <= 32768.f;
           });
}
} // namespace Coop
