#pragma once
#include <join/SaveTypes.h>

namespace Coop
{
[[nodiscard]] std::optional<CharacterRoster> ResolveRoster(const WorldSave& aSave, const CharacterRoster& aPlaying);
[[nodiscard]] RestoredBody PlaceOnLoad(const WorldSave& aSave, const Character& aSelected, const ActorRecord* apBefore,
                                       const Character& aHost);
} // namespace Coop
