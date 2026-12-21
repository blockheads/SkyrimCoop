#include <Messages/BodyMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <core/rules/Location.h>
#include <movement/Motion.h>
#include <movement/rules/Motion.h>
#include <utility>

namespace Coop
{
namespace
{
std::optional<FallenActor> Fallen(const MovementPort& aPort, const CopyView& aActors, const Representation& aRow,
                                  std::span<const ActorSource> aSources)
{
    const auto body = aRow.record.actor.body;
    if (aRow.record.owner == aActors.here)
    {
        const auto source = std::ranges::find(aSources, body, &ActorSource::body);
        if (source != aSources.end())
            return *source;
    }
    const auto seen = aPort.ObserveController(aActors.world, body);
    if (seen && seen->key.world == aActors.world && seen->key.body == body && seen->key.form &&
        seen->key.registration && (seen->key.model || aRow.record.player) &&
        (aRow.record.owner == aActors.here || aRow.binding == seen->key))
        return seen->key;
    return {};
}
} // namespace

std::optional<Location> Motion::Displayed(GameLoop, ActorLife aBody) const
{
    if (m_pPort)
    {
        const auto seen = m_pPort->ObserveController(m_session.World(), aBody);
        if (seen && seen->key.model && seen->key.world == m_session.World() && seen->key.body == aBody)
            return seen->place;
    }
    return {};
}

const MotionState* Motion::Current(SubjectId aId) const
{
    const auto* track = Find(m_tracks, aId);
    return track ? &track->state : nullptr;
}

bool Motion::Positioned(const ActorKey& aKey) const
{
    if (!m_pPort)
        return true;
    const auto* track = Find(m_tracks, aKey.body.actor);
    if (!track || track->state.latest.body != aKey.body)
        return false;
    if (track->attached || m_ragdolls.contains(aKey.body.actor) || track->state.latest.place.lying ||
        (track->state.writer == m_session.Local() && !track->jump))
        return true;
    if (track->jump || !track->landed.SameModel(aKey))
        return false;
    const auto seen = m_pPort->ObserveController(aKey.world, aKey.body);
    const auto target = track->Target(m_clock.Tick());
    return StandsAt(seen, aKey, target, seen && m_pPort->Borders(seen->place.cell, target.cell),
                    !seen || m_pPort->Holds(seen->place.cell));
}

bool Motion::Elsewhere(const ActorKey& aKey) const
{
    const auto* track = Find(m_tracks, aKey.body.actor);
    return m_pPort && track && track->state.latest.body == aKey.body && track->state.writer != m_session.Local() &&
           !m_pPort->Holds(track->state.latest.place.cell);
}

bool Motion::Indoors(const Location& aFrom, const Location& aTo) const
{
    return m_pPort && m_pPort->Indoors(aFrom.cell, aTo.cell);
}

void Motion::Change(const MotionEdit& aEdit)
{
    m_session.Send(MessageFrom<RequestMotionEdit>(aEdit));
}

void Motion::Report(const MovementReport& aReport, std::optional<int32_t> aLight)
{
    const auto& sample = aReport.sample;
    const auto* state = Current(sample.body.actor);
    if (!aReport.edit &&
        !AcceptSample(state, m_session.Local(), sample, state && Indoors(state->latest.place, sample.place)))
        return;
    m_history[sample.body.actor] = {aReport, sample.place, false};
    if (aReport.edit)
        Change({*aReport.edit, sample});
    else
        m_session.SendPose(MessageFrom<RequestActorSample>({sample, aLight}));
}

std::optional<ActorSample> Motion::Capture(GameLoop, std::span<const ActorSource> aSources, const CopyView& aActors,
                                           uint64_t aNow, std::optional<ActorLife> aDriving, bool aPassenger,
                                           std::optional<int32_t> aLight)
{
    if (!m_pPort || !m_session.AcceptingInput())
        return {};
    std::vector<Location> players;
    if (aSources.size() > 1)
        for (const auto& [id, actor] : aActors.actors)
            if (actor.record.player)
            {
                const auto* state = Current(id);
                if (!state || state->latest.body != actor.record.actor.body)
                {
                    players.clear();
                    break;
                }
                players.push_back(state->latest.place);
            }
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
        auto place = m_pPort->ReadLocation(source);
        if (!place || !ValidLocation(*place) || m_ragdolls.contains(id))
            continue;
        if (source.body == aDriving && track && track->state.writer == aActors.here)
            lastDrive = ActorSample{source.body, track->state.latest.action, aNow, *place};
        const auto* row = Find(aActors.actors, id);
        if (row && row->record.actor.state.dead)
        {
            if (source.body == aActors.local)
                m_seat.reset();
            if (track && track->state.latest.body == source.body)
                if (auto report = RecordFall(aActors.here, track->state, m_history[id].sent, *place, aNow,
                                             Indoors(track->state.latest.place, *place)))
                    Report(*report);
        }
        else
        {
            if (source.body == aActors.local)
            {
                if (aPassenger)
                    m_seat = PassengerSeat{source.body, *place, aNow};
                else if (m_seat && (aDriving || !LeavingSeat(*m_seat, source.body, *place, aNow)))
                    m_seat.reset();
                // This is a playback instruction. The local controller keeps its real collisions.
                if (m_seat)
                    place->collides = false;
            }
            // Compare consecutive native observations, even while awaiting a reliable start's action ID.
            auto& history = m_history[id];
            if (history.previous)
                history.jumped |=
                    ArrivesAt(*history.previous, *place, m_pPort->Borders(history.previous->cell, place->cell));
            const auto interval = SampleInterval(row ? &row->record : nullptr, *place, players,
                                                 source.fighting || source.body == aDriving);
            const auto jump = history.previous ? std::optional{history.jumped} : std::nullopt;
            history.previous = *place;
            if (auto report = RecordMovement(source.body, aActors.here, track ? &track->state : nullptr, history.sent,
                                             *place, aNow, interval, jump))
                Report(*report, source.body == aActors.local ? aLight : std::nullopt);
        }
    }
    RecordCopyFalls(aActors, aNow);
    return lastDrive;
}

void Motion::RecordCopyFalls(const CopyView& aActors, uint64_t aNow)
{
    // A guest can own the fall of a copy it never owns as an actor.
    for (const auto& [id, track] : m_tracks)
    {
        if (m_ragdolls.contains(id) || track.state.writer != aActors.here || track.state.resting)
            continue;
        const auto* row = Find(aActors.actors, id);
        const auto body = track.state.latest.body;
        if (!row || row->record.owner == aActors.here || row->record.actor.body != body ||
            !row->record.actor.state.dead || !row->binding)
            continue;
        const auto seen = m_pPort->ObserveController(aActors.world, body);
        if (seen && seen->key == *row->binding)
            if (auto report = RecordFall(aActors.here, track.state, m_history[id].sent, seen->place, aNow,
                                         Indoors(track.state.latest.place, seen->place)))
                Report(*report);
    }
}

Location Motion::Track::Target(uint64_t aTick) const
{
    const auto through = state.resting ? std::min(aTick, points.back().tick) : aTick;
    const auto path = points.size() == 1 ? points.front().place : Interpolate(points[0], points[1], through);
    return FollowPath(path, correction, aTick);
}

void Motion::Track::Append(const ActorSample& aPoint, uint64_t aTick)
{
    const auto& last = points.back();
    if (aPoint.tick <= last.tick)
    {
        // A stale snapshot's clock origin was replaced by a live one. Never interpolate backwards.
        if (!predicted && !jump)
            predicted = Target(aTick);
        points.clear();
        correction = {};
    }
    // With only a start, allow an ordinary first interval to begin immediately. If
    // opening samples were lost, the copy has instead been standing here for a while.
    else if (!predicted && !jump && last.tick < aTick &&
             (points.size() > 1 || aPoint.tick < aTick || aTick - last.tick > 100))
        predicted = Target(aTick);
    points.push_back(aPoint);
}

void Motion::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow)
{
    if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        m_ragdolls.erase(retired->actor);
        m_tracks.erase(retired->actor);
        if (const auto* last = Find(m_history, retired->actor);
            last && (!last->sent || last->sent->sample.body == *retired))
            m_history.erase(retired->actor);
        m_clock.Retire(retired->actor);
    }
    if (const auto* group = MessageAs<NotifyBodyTrack>(aNotice); group && group->latest.id.life != LifeId{})
    {
        const auto id = group->latest.id.subject;
        if (group->latest.phase == BodyPhase::Standing)
        {
            m_history.erase(id);
            auto* track = Find(m_tracks, id);
            if (m_ragdolls.erase(id) && track && track->state.writer != m_session.Local() &&
                track->state.latest.body == ActorLife{id, group->latest.id.life})
            {
                // It stands where it lay. The walk before the fall ended somewhere else.
                auto& latest = track->state.latest;
                latest.place = group->latest.root;
                latest.place.lying = false;
                auto point = latest;
                point.tick = m_clock.Tick();
                *track = {track->state, {point}, true};
            }
        }
        else
            m_ragdolls.insert(id);
    }
    if (const auto* state = MessageAs<NotifyMotionState>(aNotice))
    {
        const auto id = state->latest.body.actor;
        const auto* previousState = Current(id);
        if (!AcceptMotion(previousState, *state))
            return;
        m_ragdolls.erase(id);
        const bool jump = PlaceOnReceipt(previousState, *state, m_session.Local());
        if (previousState && previousState->writer != state->writer)
            m_history.erase(id);
        auto point = state->latest;
        // Inherit the position on our timeline. An old writer can be ahead of us.
        if (point.tick)
            point.tick = m_clock.Observe(id, state->writer, {point.tick}, aNow, false).value;
        else if (const auto* previous = Find(m_tracks, id))
            point.tick = std::clamp(previous->points.back().tick, m_clock.Tick(), std::max(aNow, m_clock.Tick()));
        else
            point.tick = m_clock.Tick();
        auto* track = Find(m_tracks, id);
        if (track && track->points.size() > 1 && FinishesPath(track->state, *state))
        {
            // Seal the sample stream immediately, while letting the visible path reach its end.
            track->Append(point, m_clock.Tick());
            track->state = *state;
        }
        else
            m_tracks[id] = {*state, {point}, jump};
    }
    if (const auto* sample = MessageAs<NotifyActorSample>(aNotice))
    {
        auto* track = Find(m_tracks, sample->body.actor);
        if (!track || !AcceptSample(&track->state, track->state.writer, *sample,
                                    Indoors(track->state.latest.place, sample->place)))
            return;
        const bool inherited = !track->state.latest.tick;
        track->state.latest = *sample;
        auto point = *sample;
        point.tick = m_clock.Observe(sample->body.actor, track->state.writer, {point.tick}, aNow, true).value;
        if (inherited && track->points.back().tick >= point.tick)
            track->points.back().tick = std::min(m_clock.Tick(), point.tick);
        track->Append(point, m_clock.Tick());
    }
}

void Motion::Advance(GameLoop, uint64_t aNow)
{
    const auto previous = m_clock.Tick();
    m_frame = PaceMovement(m_frame, aNow, m_pPort ? m_pPort->FrameSeconds() : 0.f);
    m_clock.Advance(m_frame.tick);
    const auto tick = m_clock.Tick();
    for (auto& [id, track] : m_tracks)
    {
        auto& points = track.points;
        const auto trim = [&](uint64_t through) {
            while (points.size() > 2 && (points[1].tick <= through || points.size() > 256))
                points.pop_front();
        };
        // Compare once against the whole received batch. Intermediate guesses were never displayed.
        // A reliable stop can arrive in the same batch as the last missed strides.
        const bool hitch = !track.jump && points.size() > 1 && tick - previous > 250;
        if (hitch && !track.predicted)
            track.predicted = track.Target(previous);
        if (track.predicted)
        {
            const auto at = hitch ? tick : previous;
            trim(at);
            if (track.Target(at) != *track.predicted)
            {
                track.correction = {};
                track.correction = CorrectPath(*track.predicted, track.Target(at), at);
            }
            track.predicted.reset();
        }
        trim(tick);
    }
}

void Motion::Present(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                     std::span<const ActorLife> aAttached, std::span<const ActorLife> aPaired,
                     std::span<const ActorLife> aSliding, std::optional<ActorLife> aDriving)
{
    if (!m_pPort)
        return;
    std::vector<DriveTarget> targets;
    targets.reserve(m_tracks.size());
    for (auto& [id, track] : m_tracks)
    {
        const auto prior = std::exchange(track.stride, {});
        const auto& latest = track.state.latest;
        const auto* row = Find(aActors.actors, id);
        const bool dead = row && row->record.actor.body == latest.body && row->record.actor.state.dead;
        const bool paired = !latest.place.lying && std::ranges::find(aPaired, latest.body) != aPaired.end();
        const bool slides = std::ranges::find(aSliding, latest.body) != aSliding.end() &&
                            FollowsInPair(track.state, aActors.here, dead);
        track.attached = aDriving == latest.body || std::ranges::find(aAttached, latest.body) != aAttached.end() ||
                         (paired && !slides);
        // Keep the native approach. A grant inherits the host's pre-mount position.
        if (aDriving == latest.body)
        {
            if (track.state.writer == aActors.here)
                track.jump = false;
            continue;
        }
        // A playing pair holds its marks until the blow hands placement to the fall.
        if (m_ragdolls.contains(id) || track.attached)
            continue;
        if (dead)
        {
            if (PlaceFall(track.state, aActors.here, track.jump))
                if (const auto actor = Fallen(*m_pPort, aActors, *row, aSources))
                    track.jump = !m_pPort->PlaceFallen(*actor, latest.place);
            continue;
        }
        const auto seen = m_pPort->ObserveController(aActors.world, latest.body);
        if (seen && seen->key.model && track.state.writer != aActors.here && !track.landed.SameModel(seen->key))
        {
            // A rebuild starts at the live path, never at a guess made for its old controller.
            track.jump = true;
            track.correction = {};
        }
        const auto target = track.Target(m_clock.Tick());
        const bool border = seen && m_pPort->Borders(seen->place.cell, target.cell);
        const auto step = DecideStep(aActors.world, aActors.here, track.state, row, seen, target, track.jump, border);
        if (!seen)
            continue;
        auto placed = target;
        switch (step)
        {
        case TravelStep::Hold:
            break;
        case TravelStep::AirborneRide:
            // The foot placement job still needs the driver's height between placements.
            targets.push_back({seen->key, target, true});
            if (!track.jump && seen->place == target)
                break;
            [[fallthrough]];
        case TravelStep::Place:
        {
            const bool ridden = track.state.driver != ActorLife{} && track.state.writer != aActors.here;
            placed = PlaceHeight(target, ridden ? m_pPort->GroundUnder(seen->key, target) : std::nullopt);
            // A restored landing starts a fresh stream at tick zero, even for a short same-cell recall.
            m_pPort->Place(seen->key, placed, (track.jump && !latest.tick) || ArrivesAt(seen->place, target, border));
            break;
        }
        case TravelStep::Drive:
        {
            const bool ridden = track.state.driver != ActorLife{};
            if (!ridden && !slides && !seen->ragdolled)
                track.stride = NextStride(prior, seen->place, target, m_clock.Tick());
            else
                track.stride = {target};
            targets.push_back({seen->key, track.stride.goal, ridden, slides, track.stride.shortStep,
                               ridden && StoppedRide(prior.goal, target)});
            break;
        }
        }
        if (track.jump && (step == TravelStep::Place || step == TravelStep::AirborneRide))
        {
            const auto after = m_pPort->ObserveController(aActors.world, track.state.latest.body);
            // A move into another cell lands later in the frame (37618 on entering high process). Read it next frame.
            if (after && after->key == seen->key && seen->place.cell == target.cell && Reached(after->place, placed))
            {
                track.landed = after->key;
                track.jump = false;
            }
        }
    }
    m_pPort->SetDriveTargets(targets);
}
} // namespace Coop
