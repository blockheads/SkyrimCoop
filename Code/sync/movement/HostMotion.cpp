#include <Messages/PlaybackMessages.h>
#include <core/Lookup.h>
#include <movement/HostMotion.h>
#include <movement/rules/HostTrack.h>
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
    const auto id = aEdit.sample.body.actor;
    if (auto change = DecideEdit(Find(m_bodies, id), apActor, Find(m_tracks, id), aSender, m_host, aEdit))
        Install(*change);
}

bool HostMotion::OnSample(PlayerId aSender, const ActorRole* apActor, const ActorSample& aSample)
{
    auto* track = Find(m_tracks, aSample.body.actor);
    if (!TakesSample(Find(m_bodies, aSample.body.actor), apActor, track, aSender, aSample))
        return false;
    track->latest = aSample;
    m_out.RelayPose(MessageFrom<NotifyActorSample>(aSample));
    return true;
}

void HostMotion::StartDriving(const ActorRole* apHorse, const ActorRole* apDriver)
{
    if (!apHorse || !apDriver)
        return;
    if (const auto* track = Find(m_tracks, apHorse->body.actor))
        if (auto next = DecideHandoff(*apHorse, *apDriver, *track))
            Install(*next);
}

void HostMotion::StopDriving(ActorLife aDriver, const std::optional<ActorSample>& aLast)
{
    if (aLast)
        if (auto* track = Find(m_tracks, aLast->body.actor); KeepsLastDrive(track, aDriver, *aLast))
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
    if (const auto fall = OpenFall(Find(m_tracks, aBody.actor), aBody, aOwner))
    {
        m_bodies[aBody.actor] = aBody;
        Install(*fall);
    }
}

PlayerId HostMotion::FallWriter(ActorLife aBody, PlayerId aOwner) const
{
    return WriterOfFall(Find(m_bodies, aBody.actor), Find(m_tracks, aBody.actor), aBody, aOwner);
}

void HostMotion::FollowBody(const BodyTrack& aTrack, bool aChange)
{
    const auto state = FollowCorpse(aTrack);
    if (!state)
        return;
    const auto body = state->latest.body;
    m_bodies[body.actor] = body;
    m_tracks[body.actor] = *state;
    if (aChange)
        m_out.Broadcast(MessageFrom<NotifyMotionState>(*state));
}

void HostMotion::WriterLeft(PlayerId aPlayer)
{
    for (const auto& [id, body] : m_bodies)
        if (const auto rest = SettleFall(body, Find(m_tracks, id), aPlayer, m_host))
            Install(*rest);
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
        m_out.SendTo(aPlayer, MessageFrom<NotifyMotionState>(SnapshotMotion(track)));
}
} // namespace Coop
