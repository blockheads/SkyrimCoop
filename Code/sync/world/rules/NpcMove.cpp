#include <algorithm>
#include <cmath>
#include <world/rules/NpcMove.h>

namespace Coop
{
bool MayMoveNpc(PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor, const NpcMove& aMove)
{
    if (aMove.target == ActorLife{})
    {
        if (!aMove.marker || aMove.marker == 0x14 || aMove.marker >= 0xff000000)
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

bool SubmitNpcMove(bool aHost, ActorLife aLocal, const NpcMove& aMove)
{
    return !aHost && aMove.player == aLocal;
}

bool QueueNpcMove(PlayerId aHost, PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor,
                  const NpcMove& aMove)
{
    return aSender != aHost && MayMoveNpc(aSender, aPlayer, aActor, aMove);
}

bool RetireNpcMove(const NpcMove& aMove, ActorLife aBody)
{
    return aMove.player == aBody || aMove.actor == aBody || aMove.target == aBody;
}

NpcMovePlan PlanNpcMove(const NpcMove& aMove, ActorLife aLocal, std::span<const ActorSource> aSources,
                        const std::pair<ActorLife, PlayerId>* apPlayer, const std::pair<ActorLife, PlayerId>* apGuest)
{
    const auto actor = std::ranges::find(aSources, aMove.actor, &ActorSource::body);
    if (actor == aSources.end() || !actor->handle || actor->playback != PlayerId{} || !apPlayer ||
        apPlayer->first != aMove.player)
        return {};
    if (aMove.marker)
        return {*actor, aMove.marker};
    if (aMove.target == aLocal)
        return {*actor, 0, ActorSource{aLocal}};
    if (apGuest)
    {
        if (apGuest->first != aMove.target)
            return {};
        return {*actor, 0, aMove.target};
    }
    const auto target = std::ranges::find(aSources, aMove.target, &ActorSource::body);
    if (target == aSources.end() || !target->handle)
        return {};
    return {*actor, 0, *target};
}

std::optional<MoveMarker> LiveMarker(const std::optional<ObjectFacts>& aHere)
{
    if (!aHere || !aHere->base || aHere->state.flags.deleted)
        return {};
    return aHere->address;
}
} // namespace Coop
