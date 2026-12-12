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

std::optional<ActorSample> Motion::Capture(GameLoop, std::span<const ActorSource> aSources, uint64_t aNow,
                                           std::optional<ActorLife> aDriving)
{
    if (!m_pPort || !m_session.AcceptingInput())
        return {};
    std::optional<ActorSample> lastDrive;
    for (const auto& source : aSources)
    {
        if (source.playback != PlayerId{})
            continue;
        // The host must place the inherited last sample before recording its own position again.
        const auto id = source.body.actor;
        const auto* track = Find(m_tracks, id);
        if (track && track->jump && track->state.resting && track->state.writer == m_session.Local())
            continue;
        const auto place = m_pPort->ReadLocation(source);
        if (!place)
            continue;
        if (source.body == aDriving && track && track->state.writer == m_session.Local())
            lastDrive = ActorSample{source.body, track->state.latest.action, aNow, *place};
        auto& last = m_sent[id];
        const auto report =
            RecordMovement(source.body, m_session.Local(), track ? &track->state : nullptr, last, *place, aNow);
        if (!report)
            continue;
        last = report;
        if (report->edit)
            Change({*report->edit, report->sample});
        else
            Sample(m_session.World(), report->sample);
    }
    return lastDrive;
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
    {
        m_tracks.erase(retired->actor);
        if (const auto* last = Find(m_sent, retired->actor); last && *last && (*last)->sample.body == *retired)
            m_sent.erase(retired->actor);
        m_clock.Retire(retired->actor);
    }
    if (const auto* state = MessageAs<NotifyMotionState>(aNotice))
    {
        const auto id = state->latest.body.actor;
        const bool jump = PlaceOnReceipt(Current(id), *state, m_session.Local());
        auto point = state->latest;
        // Inherit the position on our timeline. An old writer can be ahead of us.
        if (point.tick)
            point.tick = m_clock.Observe(id, state->writer, {point.tick}, aNow, false).value;
        else if (const auto* previous = Find(m_tracks, id))
            point.tick = std::clamp(previous->points.back().tick, m_clock.Tick(), std::max(aNow, m_clock.Tick()));
        else
            point.tick = m_clock.Tick();
        m_tracks[id] = {*state, {point}, jump};
    }
    if (const auto* sample = MessageAs<NotifyActorSample>(aNotice))
    {
        auto* track = Find(m_tracks, sample->body.actor);
        if (!track || !AcceptSample(&track->state, track->state.writer, *sample))
            return;
        const bool inherited = !track->state.latest.tick;
        track->state.latest = *sample;
        auto point = *sample;
        point.tick = m_clock.Observe(sample->body.actor, track->state.writer, {point.tick}, aNow, true).value;
        if (inherited && track->points.back().tick >= point.tick)
            track->points.back().tick = std::min(m_clock.Tick(), point.tick);
        track->points.push_back(point);
    }
}

void Motion::Advance(GameLoop, uint64_t aNow)
{
    m_clock.Advance(aNow);
    for (auto& [id, track] : m_tracks)
    {
        auto& points = track.points;
        while (points.size() > 2 && (points[1].tick <= m_clock.Tick() || points.size() > 256))
            points.pop_front();
    }
}

void Motion::Present(GameLoop, const CopyView& aActors, std::span<const ActorLife> aAttached,
                     std::span<const ActorLife> aPaired, std::optional<ActorLife> aDriving)
{
    if (!m_pPort)
        return;
    std::vector<Controller> targets;
    targets.reserve(m_tracks.size());
    for (auto& [id, track] : m_tracks)
    {
        const auto& latest = track.state.latest;
        // Keep the native approach. A grant inherits the host's pre-mount position.
        if (aDriving == latest.body)
        {
            if (track.state.writer == aActors.here)
                track.jump = false;
            continue;
        }
        // A playing pair owns both marks until the blow hands placement to the fall.
        if (std::ranges::find(aAttached, latest.body) != aAttached.end() ||
            (!latest.place.lying && std::ranges::find(aPaired, latest.body) != aPaired.end()))
            continue;
        const auto& points = track.points;
        const auto target =
            points.size() == 1 ? points.front().place : Interpolate(points[0], points[1], m_clock.Tick());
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
            targets.push_back({seen->key, target});
            break;
        }
        if (track.jump && step == TravelStep::Place)
        {
            const auto after = m_pPort->ObserveController(aActors.world, track.state.latest.body);
            if (after && after->key == seen->key && Reached(after->place, target))
                track.jump = false;
        }
    }
    m_pPort->SetDriveTargets(targets);
}
} // namespace Coop
