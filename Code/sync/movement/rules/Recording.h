#pragma once
#include <copy/CopyTypes.h>
#include <movement/MovementTypes.h>
#include <span>
#include <vector>

namespace Coop
{
[[nodiscard]] bool RecordsSource(const ActorSource& aSource, const PathTrack* apTrack, bool aRagdoll, PlayerId aHere);
// Empty when any player's position is unknown, which keeps every actor at full detail.
[[nodiscard]] std::vector<Location> PartyPlaces(const CopyView& aActors, const std::map<SubjectId, PathTrack>& aTracks,
                                                size_t aSources);
[[nodiscard]] bool MovesActively(const ActorSource& aSource, std::optional<ActorLife> aDriving);
[[nodiscard]] std::optional<ActorSample> LastDrive(const ActorSource& aSource, std::optional<ActorLife> aDriving,
                                                   const PathTrack* apTrack, PlayerId aHere, const Location& aPlace,
                                                   uint64_t aNow);
[[nodiscard]] std::optional<PassengerSeat> NextSeat(const std::optional<PassengerSeat>& aLast, ActorLife aRider,
                                                    const Location& aPlace, uint64_t aNow, bool aDead, bool aPassenger,
                                                    bool aDriving);
[[nodiscard]] Location PlaybackPlace(Location aPlace, const std::optional<PassengerSeat>& aSeat);
[[nodiscard]] std::optional<int32_t> CarriedLight(ActorLife aBody, ActorLife aLocal, std::optional<int32_t> aLight);
[[nodiscard]] bool RecordsCopyFall(const MotionState& aTrack, const Representation* apRow, bool aRagdoll,
                                   PlayerId aHere);
} // namespace Coop
