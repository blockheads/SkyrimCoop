#include <movement/rules/HostTrack.h>
#include <movement/rules/Motion.h>

namespace Coop
{
std::optional<MotionState> DecideEdit(const ActorLife* apFallen, const ActorRole* apActor, const MotionState* apTrack,
                                      PlayerId aSender, PlayerId aHost, const MotionEdit& aEdit)
{
    // A fallen body takes no start or teleport. Its writer can only let it rest.
    return apFallen ? RestBody(apTrack, aSender, aHost, aEdit) : DecideMotion(apActor, apTrack, aSender, aEdit);
}

bool TakesSample(const ActorLife* apFallen, const ActorRole* apActor, const MotionState* apTrack, PlayerId aSender,
                 const ActorSample& aSample)
{
    const bool falling = apFallen && *apFallen == aSample.body;
    return (falling || CanMove(apActor, aSample.body)) && AcceptSample(apTrack, aSender, aSample);
}

bool KeepsLastDrive(const MotionState* apTrack, ActorLife aDriver, const ActorSample& aLast)
{
    return apTrack && apTrack->driver == aDriver && AcceptSample(apTrack, apTrack->writer, aLast);
}

std::optional<MotionState> OpenFall(const MotionState* apTrack, ActorLife aBody, PlayerId aOwner)
{
    // Outside a pair the dying player observes the fall. End the living actor's sample stream.
    if (!apTrack || apTrack->latest.body != aBody)
        return {};
    return MotionState{ActorSample{aBody, {}, 0, apTrack->latest.place}, aOwner};
}

PlayerId WriterOfFall(const ActorLife* apFallen, const MotionState* apTrack, ActorLife aBody, PlayerId aOwner)
{
    return apFallen && *apFallen == aBody && apTrack ? apTrack->writer : aOwner;
}

std::optional<MotionState> FollowCorpse(const BodyTrack& aTrack)
{
    const auto& sample = aTrack.latest;
    if (sample.phase != BodyPhase::Dead)
        return {};
    return MotionState{{{sample.id.subject, sample.id.life}, sample.action, sample.tick, sample.root},
                       aTrack.writer,
                       aTrack.resting,
                       aTrack.dragger};
}

std::optional<MotionState> SettleFall(ActorLife aFallen, const MotionState* apTrack, PlayerId aLeaving, PlayerId aHost)
{
    if (!apTrack || apTrack->writer != aLeaving || apTrack->resting)
        return {};
    return MotionState{ActorSample{aFallen, {}, 0, apTrack->latest.place}, aHost, true};
}

MotionState SnapshotMotion(MotionState aTrack)
{
    // A resting position belongs to no writer's clock. The joining game inherits it on its own.
    if (aTrack.resting)
        aTrack.latest.tick = 0;
    return aTrack;
}
} // namespace Coop
