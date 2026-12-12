#include <Messages/CopyMessages.h>
#include <Messages/PairMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <movement/Motion.h>
#include <movement/rules/Motion.h>

namespace Coop
{
const MotionState* Motion::Current(SubjectId aId) const
{
    const auto* track = Find(m_tracks, aId);
    return track ? &track->state : nullptr;
}

void Motion::Change(const MotionEdit& aEdit)
{
    m_session.Send(MessageFrom<RequestMotionEdit>(aEdit));
}

void Motion::Handover(const Handoff& aChange)
{
    m_session.Send(MessageFrom<RequestHandoff>(aChange));
}

void Motion::Drag(const BodyDrag& aRequest)
{
    m_session.Send(MessageFrom<RequestBodyDrag>(aRequest));
}

void Motion::Sample(WorldId aWorld, const ActorSample& aSample)
{
    if (aWorld == m_session.World())
        m_samples.Post(aSample);
}

void Motion::SendSamples(GameLoop)
{
    std::map<SubjectId, ActorSample> latest;
    for (const auto& sample : m_samples.Drain())
    {
        const auto id = sample.body.actor;
        if (!AcceptSample(Current(id), m_session.Local(), sample))
            continue;
        auto& current = latest[id];
        if (sample.tick > current.tick)
            current = sample;
    }
    for (const auto& [id, sample] : latest)
        m_session.SendPose(MessageFrom<RequestActorSample>(sample));
}

void Motion::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow)
{
    if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
        m_tracks.erase(retired->actor);
    if (const auto* state = MessageAs<NotifyMotionState>(aNotice))
    {
        const auto id = state->latest.body.actor;
        const bool jump = PlaceOnReceipt(Current(id), *state, m_session.Local());
        m_tracks[id] = {*state, {state->latest}, jump};
    }
    if (const auto* sample = MessageAs<NotifyActorSample>(aNotice))
    {
        auto* track = Find(m_tracks, sample->body.actor);
        if (!track || !AcceptSample(&track->state, track->state.writer, *sample))
            return;
        track->state.latest = *sample;
        track->points.push_back(*sample);
        m_arrivals.push_back({aNow, sample->tick});
    }
}

void Motion::Advance(GameLoop, uint64_t aNow)
{
    std::erase_if(m_arrivals,
                  [aNow](const Arrival& aArrival) { return aNow > aArrival.now && aNow - aArrival.now > 3000; });
    m_time = AdvanceClock(m_time, aNow, m_arrivals);
    for (auto& [id, track] : m_tracks)
    {
        auto& points = track.points;
        while (points.size() > 2 && (points[1].tick <= m_time.tick || points.size() > 256))
            points.pop_front();
    }
}

void Motion::Present(GameLoop, const CopyView& aActors, std::span<const ActorLife> aAttached,
                     std::span<const ActorLife> aPaired)
{
    if (!m_pPort)
        return;
    for (auto& [id, track] : m_tracks)
    {
        const auto& latest = track.state.latest;
        // A playing pair owns both marks until the blow hands placement to the fall.
        if (std::ranges::find(aAttached, latest.body) != aAttached.end() ||
            (!latest.place.lying && std::ranges::find(aPaired, latest.body) != aPaired.end()))
            continue;
        const auto& points = track.points;
        const auto target = points.size() == 1 ? points.front().place : Interpolate(points[0], points[1], m_time.tick);
        const auto seen = m_pPort->ObserveController(aActors.world, track.state.latest.body);
        const auto step =
            DecideStep(aActors.world, aActors.here, track.state, Find(aActors.actors, id), seen, target, track.jump);
        if (!seen)
            continue;
        switch (step)
        {
        case TravelStep::Hold:
            break;
        case TravelStep::Place:
            m_pPort->Place(seen->key, target);
            break;
        case TravelStep::Drive:
            m_pPort->Drive(seen->key, target);
            break;
        }
        if (track.jump)
        {
            const auto after = m_pPort->ObserveController(aActors.world, track.state.latest.body);
            if (after && after->key == seen->key && after->place == target)
                track.jump = false;
        }
    }
}
} // namespace Coop
