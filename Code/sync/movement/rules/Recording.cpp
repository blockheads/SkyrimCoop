#include <movement/rules/Motion.h>
#include <movement/rules/Recording.h>

namespace Coop
{
bool RecordsSource(const ActorSource& aSource, const PathTrack* apTrack, bool aRagdoll, PlayerId aHere)
{
    // Another player's playback moves this one, and a ragdoll's body stream already carries its place.
    if (aSource.playback != PlayerId{} || aRagdoll)
        return false;
    // The host must place the inherited last sample before recording its own position again.
    return !apTrack || !apTrack->jump || !apTrack->state.resting || apTrack->state.writer != aHere;
}

std::vector<Location> PartyPlaces(const CopyView& aActors, const std::map<SubjectId, PathTrack>& aTracks,
                                  size_t aSources)
{
    std::vector<Location> places;
    // A lone source is this game's player, who always moves at full detail.
    if (aSources <= 1)
        return places;
    for (const auto& [id, actor] : aActors.actors)
    {
        if (!actor.record.player)
            continue;
        const auto track = aTracks.find(id);
        if (track == aTracks.end() || track->second.state.latest.body != actor.record.actor.body)
            return {};
        places.push_back(track->second.state.latest.place);
    }
    return places;
}

bool MovesActively(const ActorSource& aSource, std::optional<ActorLife> aDriving)
{
    return aSource.fighting || aSource.body == aDriving;
}

std::optional<ActorSample> LastDrive(const ActorSource& aSource, std::optional<ActorLife> aDriving,
                                     const PathTrack* apTrack, PlayerId aHere, const Location& aPlace, uint64_t aNow)
{
    if (aSource.body != aDriving || !apTrack || apTrack->state.writer != aHere)
        return {};
    return ActorSample{aSource.body, apTrack->state.latest.action, aNow, aPlace};
}

std::optional<PassengerSeat> NextSeat(const std::optional<PassengerSeat>& aLast, ActorLife aRider,
                                      const Location& aPlace, uint64_t aNow, bool aDead, bool aPassenger, bool aDriving)
{
    if (aDead)
        return {};
    if (aPassenger)
        return PassengerSeat{aRider, aPlace, aNow};
    if (!aLast || aDriving || !LeavingSeat(*aLast, aRider, aPlace, aNow))
        return {};
    return aLast;
}

Location PlaybackPlace(Location aPlace, const std::optional<PassengerSeat>& aSeat)
{
    // This is a playback instruction. The local controller keeps its real collisions.
    if (aSeat)
        aPlace.collides = false;
    return aPlace;
}

std::optional<int32_t> CarriedLight(ActorLife aBody, ActorLife aLocal, std::optional<int32_t> aLight)
{
    return aBody == aLocal ? aLight : std::nullopt;
}

bool RecordsCopyFall(const MotionState& aTrack, const Representation* apRow, bool aRagdoll, PlayerId aHere)
{
    // A guest can own the fall of a copy it never owns as an actor.
    if (aRagdoll || aTrack.writer != aHere || aTrack.resting || !apRow || !apRow->binding)
        return false;
    const auto& record = apRow->record;
    return record.owner != aHere && record.actor.body == aTrack.latest.body && record.actor.state.dead;
}
} // namespace Coop
