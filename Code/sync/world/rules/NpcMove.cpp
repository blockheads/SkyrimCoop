#include <algorithm>
#include <cmath>
#include <world/rules/NpcMove.h>

namespace Coop
{
bool MayMoveNpc(PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor, const NpcMove& aMove)
{
    if (aMove.target == ActorLife{})
    {
        if (!aMove.marker || aMove.marker == kPlayerRef || aMove.marker >= 0xff000000)
            return false;
    }
    else if (aMove.marker || aMove.target == aMove.actor || aMove.target.actor == SubjectId{} ||
             aMove.target.life == LifeId{})
        return false;
    return aPlayer.player && aPlayer.alive && aPlayer.owner == aSender && aPlayer.body == aMove.player &&
           !aActor.player && aActor.alive && !aActor.use && aActor.body == aMove.actor &&
           std::ranges::all_of(aMove.offset, [](float value) {
               return std::isfinite(value) && std::abs(value) <= 32768.f;
           });
}
} // namespace Coop
