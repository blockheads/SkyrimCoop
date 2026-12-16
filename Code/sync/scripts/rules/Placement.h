#pragma once
#include <copy/CopyTypes.h>
#include <scripts/ScriptTypes.h>

namespace Coop
{
[[nodiscard]] const ScriptMember* PlacementOwner(const ScriptView& aView, PlayerId aSender, const ScriptPlace& aCall);
[[nodiscard]] bool TemporaryMarker(const ScriptPlacement& aWhat, const CreatedReference& aMade);
[[nodiscard]] bool PlacementExpired(uint64_t aNow, uint64_t aStart);
[[nodiscard]] std::optional<ActorLife> PlacedActor(ObjectAddress aMade, std::span<const ActorSource> aSources);
[[nodiscard]] std::optional<LocalPlacement> PlacedCopy(const CopyView& aView, const ScriptPlaced& aAnswer,
                                                       std::optional<ObjectAddress> aObject);
} // namespace Coop
