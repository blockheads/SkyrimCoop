#pragma once
#include <join/SaveTypes.h>

namespace Coop
{
[[nodiscard]] bool AtSavedPosition(const Location& aSeen, const Location& aTarget);
[[nodiscard]] bool HasActorTimers(const CharacterSheet& aSheet);
[[nodiscard]] std::optional<PoolDamage> GuestDamage(PlayerId aOwner, ActorLife aBody, const CharacterSheet& aSheet,
                                                    const ActorRecord* apActor);
// Only project onto a copy of the accepted record. Ignore obsolete seats.
[[nodiscard]] bool AdvanceActorTimers(Character& aCharacter, float aPlayedSeconds);
[[nodiscard]] bool ApplyGuestSamples(WorldSave& aSave, const GuestSamples& aSamples);
// Use the recorded host when available. A solo file has only Skyrim's loaded bag.
[[nodiscard]] std::optional<Bag> WorldBindings(const Bag& aHost, const WorldSave* apSaved = nullptr);
// An invalid host fails the load. A missing row in the result rejects just that guest.
[[nodiscard]] std::optional<CharacterRoster> FollowHost(const WorldSave* apRecords, const Character& aLocal,
                                                        const CharacterRoster& aGuests, StoryId aFallback,
                                                        ReloadContext aContext = {});
} // namespace Coop
