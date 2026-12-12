#include <Messages/PlaybackMessages.h>
#include <core/Lookup.h>
#include <movement/HostMotion.h>
#include <movement/rules/Motion.h>

namespace Coop
{
void HostMotion::Install(MotionState aState)
{
    // Teleports and rest also close the old sample stream.
    aState.latest.action = m_out.NewAction();
    m_tracks[aState.latest.body.actor] = aState;
    m_out.Broadcast(MessageFrom<NotifyMotionState>(aState));
}

void HostMotion::OnEdit(PlayerId aSender, const ActorRole* apActor, const MotionEdit& aEdit)
{
    if (m_bodies.contains(aEdit.sample.body.actor))
    {
        if (auto state = RestBody(Find(m_tracks, aEdit.sample.body.actor), aSender, m_host, aEdit))
            Install(*state);
        return;
    }
    if (auto change = DecideMotion(apActor, Find(m_tracks, aEdit.sample.body.actor), aSender, aEdit))
        Install(*change);
}

bool HostMotion::OnSample(PlayerId aSender, const ActorRole* apActor, const ActorSample& aSample)
{
    auto* track = Find(m_tracks, aSample.body.actor);
    const auto* fallen = Find(m_bodies, aSample.body.actor);
    if ((!CanMove(apActor, aSample.body) && (!fallen || *fallen != aSample.body)) ||
        !AcceptSample(track, aSender, aSample))
        return false;
    track->latest = aSample;
    m_out.RelayPose(MessageFrom<NotifyActorSample>(aSample));
    return true;
}

void HostMotion::OnHandoff(PlayerId aSender, const ActorRole* apActor, const ActorRole* apDriver,
                           const Handoff& aChange)
{
    if (auto result = DecideHandoff(apActor, apDriver, Find(m_tracks, aChange.body.actor), m_host, aSender, aChange))
        Install(*result);
}

void HostMotion::StartDriving(const ActorRole* apHorse, const ActorRole* apDriver)
{
    if (!apHorse || !apDriver)
        return;
    if (const auto* track = Find(m_tracks, apHorse->body.actor))
        OnHandoff(m_host, apHorse, apDriver, {apHorse->body, track->latest.action, apDriver->body});
}

void HostMotion::StopDriving(ActorLife aDriver, const std::optional<ActorSample>& aLast)
{
    if (aLast)
        if (auto* track = Find(m_tracks, aLast->body.actor);
            track && track->driver == aDriver && AcceptSample(track, track->writer, *aLast))
            track->latest = *aLast;
    DriverGone(aDriver);
}

void HostMotion::DriverGone(ActorLife aBody)
{
    for (const auto& [id, track] : m_tracks)
        if (auto rest = EndDrive(track, aBody, m_host))
            Install(*rest);
}

void HostMotion::Fall(const Fatality& aDeath)
{
    m_bodies[aDeath.blow.victim.actor] = aDeath.blow.victim;
    Install({aDeath.blow.fall, aDeath.writer});
}

void HostMotion::Fall(ActorLife aBody, PlayerId aOwner)
{
    // Outside a pair the dying player observes the fall. End the living actor's sample stream.
    if (const auto place = Position(aBody))
    {
        m_bodies[aBody.actor] = aBody;
        Install({ActorSample{aBody, {}, 0, *place}, aOwner});
    }
}

PlayerId HostMotion::FallWriter(ActorLife aBody, PlayerId aOwner) const
{
    const auto* fallen = Find(m_bodies, aBody.actor);
    const auto* track = Find(m_tracks, aBody.actor);
    return fallen && *fallen == aBody && track ? track->writer : aOwner;
}

void HostMotion::FollowBody(const BodyTrack& aTrack, bool aChange)
{
    const auto& sample = aTrack.latest;
    if (sample.phase != BodyPhase::Dead)
        return;
    const ActorLife body{sample.id.subject, sample.id.life};
    m_bodies[body.actor] = body;
    auto& track = m_tracks[body.actor];
    track = {{body, sample.action, sample.tick, sample.root}, aTrack.writer, aTrack.resting, aTrack.dragger};
    if (aChange)
        m_out.Broadcast(MessageFrom<NotifyMotionState>(track));
}

void HostMotion::Drag(PlayerId aSender, const ActorRole* apDragger, const BodyDrag& aRequest)
{
    if (m_bodies.contains(aRequest.body.actor))
        if (auto change = DecideDrag(Find(m_tracks, aRequest.body.actor), apDragger, aSender, aRequest))
            Install(*change);
}

void HostMotion::WriterLeft(PlayerId aPlayer)
{
    for (const auto& [id, body] : m_bodies)
        if (const auto* track = Find(m_tracks, id); track && track->writer == aPlayer && !track->resting)
            Install({ActorSample{body, {}, 0, track->latest.place}, m_host, true});
}

void HostMotion::Retire(ActorLife aBody)
{
    m_bodies.erase(aBody.actor);
    m_tracks.erase(aBody.actor);
    DriverGone(aBody);
}

void HostMotion::Restore(const ActorRole& aOwner, const MotionState& aSaved)
{
    if (const auto state = RestoreMotion(aOwner, aSaved, m_host))
    {
        if (!aOwner.alive)
            m_bodies[aOwner.body.actor] = aOwner.body;
        Install(*state);
    }
}

std::optional<Location> HostMotion::Position(ActorLife aBody) const
{
    const auto* track = Find(m_tracks, aBody.actor);
    if (!track || track->latest.body != aBody)
        return {};
    return track->latest.place;
}

std::vector<MotionState> HostMotion::Snapshot() const
{
    std::vector<MotionState> rows;
    rows.reserve(m_tracks.size());
    for (const auto& [id, row] : m_tracks)
        rows.push_back(row);
    return rows;
}

void HostMotion::WriteSnapshot(PlayerId aPlayer)
{
    for (const auto& [id, track] : m_tracks)
    {
        auto snapshot = track;
        if (snapshot.resting)
            snapshot.latest.tick = 0;
        m_out.SendTo(aPlayer, MessageFrom<NotifyMotionState>(snapshot));
    }
}
} // namespace Coop
