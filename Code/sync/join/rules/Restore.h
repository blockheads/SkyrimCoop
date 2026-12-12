#pragma once
#include <join/SaveTypes.h>

namespace Coop
{
[[nodiscard]] bool AtSavedPosition(const Location& aSeen, const Location& aTarget);
// Ignore obsolete seats. Return whether any character gained a position.
[[nodiscard]] bool ApplyPositions(WorldSave& aSave, const GuestPositions& aPositions);
[[nodiscard]] std::optional<CharacterRoster> ResolveRoster(const WorldSave& aSave, const CharacterRoster& aPlaying,
                                                            ReloadContext aContext = {});
// An invalid host fails the load. A missing row in the result rejects just that guest.
[[nodiscard]] std::optional<CharacterRoster> FollowHost(const WorldSave* apRecords, const Character& aLocal,
                                                        const CharacterRoster& aGuests, StoryId aFallback,
                                                        ReloadContext aContext = {});
[[nodiscard]] RestoredBody PlaceOnLoad(const WorldSave& aSave, const Character& aSelected, const ActorRecord* apBefore,
                                       const Character& aHost);
} // namespace Coop
