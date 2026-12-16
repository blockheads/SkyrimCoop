#include <Messages/BodyMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <core/Lookup.h>
#include <core/rules/Location.h>
#include <movement/Motion.h>
#include <movement/rules/Display.h>
#include <movement/rules/Motion.h>
#include <movement/rules/Recording.h>

namespace Coop
{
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
    const auto id = aKey.body.actor;
    return !m_pPort || IsPositioned(aKey, Find(m_tracks, id), m_ragdolls.contains(id), m_session.Local());
}

void Motion::Change(const MotionEdit& aEdit)
{
    m_session.Send(MessageFrom<RequestMotionEdit>(aEdit));
}

void Motion::Report(const MovementReport& aReport, std::optional<int32_t> aLight)
{
    const auto& sample = aReport.sample;
    if (!aReport.edit && !AcceptSample(Current(sample.body.actor), m_session.Local(), sample))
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
    const auto players = PartyPlaces(aActors, m_tracks, aSources.size());
    std::optional<ActorSample> lastDrive;
    for (const auto& source : aSources)
    {
        const auto id = source.body.actor;
        const auto* track = Find(m_tracks, id);
        if (!RecordsSource(source, track, m_ragdolls.contains(id), m_session.Local()))
            continue;
        auto place = m_pPort->ReadLocation(source);
        if (!place || !ValidLocation(*place))
            continue;
        if (const auto drive = LastDrive(source, aDriving, track, aActors.here, *place, aNow))
            lastDrive = drive;
        const auto* row = Find(aActors.actors, id);
        const bool dead = row && row->record.actor.state.dead;
        if (source.body == aActors.local)
        {
            m_seat = NextSeat(m_seat, source.body, *place, aNow, dead, aPassenger, aDriving.has_value());
            place = PlaybackPlace(*place, m_seat);
        }
        if (dead)
        {
            if (track && track->state.latest.body == source.body)
                if (auto report = RecordFall(aActors.here, track->state, m_history[id].sent, *place, aNow))
                    Report(*report);
        }
        else
        {
            // Compare consecutive native observations, even while awaiting a reliable start's action ID.
            auto& history = m_history[id];
            if (history.previous)
                history.jumped |= ArrivesAt(*history.previous, *place);
            const auto interval =
                SampleInterval(row ? &row->record : nullptr, *place, players, MovesActively(source, aDriving));
            const auto jump = history.previous ? std::optional{history.jumped} : std::nullopt;
            history.previous = *place;
            if (auto report = RecordMovement(source.body, aActors.here, track ? &track->state : nullptr, history.sent,
                                             *place, aNow, interval, jump))
                Report(*report, CarriedLight(source.body, aActors.local, aLight));
        }
    }
    RecordCopyFalls(aActors, aNow);
    return lastDrive;
}

void Motion::RecordCopyFalls(const CopyView& aActors, uint64_t aNow)
{
    for (const auto& [id, track] : m_tracks)
    {
        const auto* row = Find(aActors.actors, id);
        if (!RecordsCopyFall(track.state, row, m_ragdolls.contains(id), aActors.here))
            continue;
        const auto seen = m_pPort->ObserveController(aActors.world, track.state.latest.body);
        if (seen && row && row->binding && seen->key == *row->binding)
            if (auto report = RecordFall(aActors.here, track.state, m_history[id].sent, seen->place, aNow))
                Report(*report);
    }
}

void Motion::Append(PathTrack& aTrack, const ActorSample& aPoint) const
{
    switch (DecideJoin(aTrack, aPoint, m_clock.Tick()))
    {
    case JoinStep::Restart:
        aTrack.points.clear();
        aTrack.correction = {};
        aTrack.predicted.reset();
        break;
    case JoinStep::Predict:
        aTrack.predicted = TargetAt(aTrack, m_clock.Tick());
        break;
    case JoinStep::Follow:
        break;
    }
    aTrack.points.push_back(aPoint);
}

void Motion::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow)
{
    if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        m_ragdolls.erase(retired->actor);
        m_tracks.erase(retired->actor);
        if (const auto* last = Find(m_history, retired->actor); last && EndsHistory(*last, *retired))
            m_history.erase(retired->actor);
        m_clock.Retire(retired->actor);
    }
    if (const auto* group = MessageAs<NotifyBodyTrack>(aNotice))
    {
        const auto id = group->latest.id.subject;
        switch (DecideRagdoll(*group))
        {
        case RagdollStep::Ignore:
            break;
        case RagdollStep::Stand:
            m_ragdolls.erase(id);
            m_history.erase(id);
            break;
        case RagdollStep::Fall:
            m_ragdolls.insert(id);
            break;
        }
    }
    if (const auto* state = MessageAs<NotifyMotionState>(aNotice))
    {
        const auto id = state->latest.body.actor;
        const auto* previousState = Current(id);
        if (!AcceptMotion(previousState, *state))
            return;
        m_ragdolls.erase(id);
        const bool jump = PlaceOnReceipt(previousState, *state, m_session.Local());
        if (ChangesWriter(previousState, *state))
            m_history.erase(id);
        auto point = state->latest;
        auto* track = Find(m_tracks, id);
        point.tick = point.tick ? m_clock.Observe(id, state->writer, {point.tick}, aNow, false).value
                                : InheritedTick(track, m_clock.Tick(), aNow);
        if (KeepsPath(track, *state))
        {
            // Seal the sample stream immediately, while letting the visible path reach its end.
            Append(*track, point);
            track->state = *state;
        }
        else
            m_tracks[id] = {*state, {point}, jump};
    }
    if (const auto* sample = MessageAs<NotifyActorSample>(aNotice))
    {
        auto* track = Find(m_tracks, sample->body.actor);
        if (!track || !AcceptSample(&track->state, track->state.writer, *sample))
            return;
        auto point = *sample;
        point.tick = m_clock.Observe(sample->body.actor, track->state.writer, {point.tick}, aNow, true).value;
        if (const auto tick = RewindInherited(*track, point.tick, m_clock.Tick()))
            track->points.back().tick = *tick;
        track->state.latest = *sample;
        Append(*track, point);
    }
}

void Motion::Advance(GameLoop, uint64_t aNow)
{
    const auto previous = m_clock.Tick();
    m_clock.Advance(aNow);
    const auto tick = m_clock.Tick();
    for (auto& [id, track] : m_tracks)
    {
        auto& points = track.points;
        const auto trim = [&](uint64_t through) {
            points.erase(points.begin(), points.begin() + static_cast<ptrdiff_t>(PointsToDrop(track, through)));
        };
        // Compare once against the whole received batch. Intermediate guesses were never displayed.
        // A reliable stop can arrive in the same batch as the last missed strides.
        const bool hitch = Hitched(track, previous, tick);
        if (hitch && !track.predicted)
            track.predicted = TargetAt(track, previous);
        if (track.predicted)
        {
            const auto at = hitch ? tick : previous;
            trim(at);
            track.correction = Recorrect(track, at);
            track.predicted.reset();
        }
        trim(tick);
    }
}

void Motion::Present(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                     std::span<const ActorLife> aAttached, std::span<const ActorLife> aPaired,
                     std::optional<ActorLife> aDriving)
{
    if (!m_pPort)
        return;
    std::vector<DriveTarget> targets;
    targets.reserve(m_tracks.size());
    for (auto& [id, track] : m_tracks)
    {
        const auto& latest = track.state.latest;
        track.attached = IsAttached(latest, aDriving, aAttached, aPaired);
        const auto* row = Find(aActors.actors, id);
        const auto placement = DecidePlacement(track, row, aDriving, m_ragdolls.contains(id), aActors.here);
        if (placement == BodyPlacement::Granted)
            track.jump = false;
        if (placement != BodyPlacement::Fall && placement != BodyPlacement::Walk)
            continue;
        const auto seen = m_pPort->ObserveController(aActors.world, latest.body);
        if (placement == BodyPlacement::Fall)
        {
            if (const auto actor = FindFallen(aActors, *row, aSources, seen))
                track.jump = !m_pPort->PlaceFallen(*actor, latest.place);
            continue;
        }
        if (NeedsLanding(track, seen, aActors.here))
        {
            track.jump = true;
            track.correction = {};
        }
        const auto target = TargetAt(track, m_clock.Tick());
        const auto step = DecideStep(aActors.world, aActors.here, track.state, row, seen, target, track.jump);
        if (!seen)
            continue;
        switch (step)
        {
        case TravelStep::Hold:
            break;
        case TravelStep::Place:
            m_pPort->Place(seen->key, target, PlacesAsArrival(track, seen->place, target));
            break;
        case TravelStep::Drive:
            targets.push_back({seen->key, target, track.state.driver != ActorLife{}});
            break;
        }
        if (track.jump && step == TravelStep::Place)
        {
            const auto after = m_pPort->ObserveController(aActors.world, track.state.latest.body);
            if (after && HasLanded(after, seen->key, target))
            {
                track.landed = after->key;
                track.jump = false;
            }
        }
    }
    m_pPort->SetDriveTargets(targets);
}
} // namespace Coop
