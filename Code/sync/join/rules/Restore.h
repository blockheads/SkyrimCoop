#pragma once
#include <join/SaveTypes.h>

namespace Coop
{
[[nodiscard]] std::optional<CharacterRoster> ResolveRoster(const WorldSave& aSave, const CharacterRoster& aPlaying);
// Skyrim already loaded the host's new character. Reuse each connected guest's current seat.
[[nodiscard]] std::optional<CharacterRoster> FollowHost(const WorldSave* apRecords, const Character& aLocal,
                                                        const CharacterRoster& aGuests, StoryId aFallback);
[[nodiscard]] RestoredBody PlaceOnLoad(const WorldSave& aSave, const Character& aSelected, const ActorRecord* apBefore,
                                       const Character& aHost);
} // namespace Coop
