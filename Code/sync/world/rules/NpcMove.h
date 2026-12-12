#pragma once
#include <Values/WorldCommand.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool MayMoveNpc(PlayerId aSender, const ActorFacts& aPlayer, const ActorFacts& aActor,
                              const NpcMove& aMove);
} // namespace Coop
