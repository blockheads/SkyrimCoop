#pragma once
#include <Values/WorldCommand.h>
#include <party/ActivityTypes.h>
#include <span>
#include <utility>
#include <world/ObjectTypes.h>

namespace Coop
{
[[nodiscard]] bool MayMoveNpc(PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor,
                              const NpcMove& aMove);

struct NpcMovePlan
{
    ActorSource actor;
    uint32_t marker{};
    std::optional<MoveMarker> destination;
};
[[nodiscard]] bool SubmitNpcMove(bool aHost, ActorLife aLocal, const NpcMove& aMove);
[[nodiscard]] bool QueueNpcMove(PlayerId aHost, PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor,
                                const NpcMove& aMove);
[[nodiscard]] bool RetireNpcMove(const NpcMove& aMove, ActorLife aBody);
[[nodiscard]] NpcMovePlan PlanNpcMove(const NpcMove& aMove, ActorLife aLocal, std::span<const ActorSource> aSources,
                                      const std::pair<ActorLife, PlayerId>* apPlayer,
                                      const std::pair<ActorLife, PlayerId>* apGuest);
[[nodiscard]] std::optional<MoveMarker> LiveMarker(const std::optional<ObjectFacts>& aHere);
} // namespace Coop
