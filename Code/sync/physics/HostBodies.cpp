#include <Messages/BodyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <physics/HostBodies.h>
#include <physics/rules/HostFlight.h>

namespace Coop
{
std::map<PlayerId, BodyTraffic> HostBodies::Traffic() const
{
    std::map<PlayerId, BodyTraffic> result;
    for (const auto& [player, viewer] : m_joined)
        if (player != m_host)
            result.emplace(player, viewer.traffic);
    return result;
}

bool HostBodies::Dragging(PlayerId aPlayer) const
{
    return std::ranges::any_of(m_flights, [&](const auto& aRow) {
        const auto& track = m_tracks.at(aRow.first);
        return track.writer == aPlayer && track.dragger != ActorLife{};
    });
}

bool HostBodies::Tracking(ActorLife aActor) const
{
    const BodyId id{aActor.actor, aActor.life};
    return BonesOwnActor(m_tracks.contains(id), m_placed.contains(id), m_returning.contains(id));
}

bool HostBodies::Available(BodyId aId) const
{
    if (aId.life != LifeId{})
        return IsAvailable(aId, m_world.actor(aId.subject), nullptr, nullptr);
    return IsAvailable(aId, nullptr, m_world.item(aId.subject), Find(m_tracks, aId));
}

bool HostBodies::Moving(PlayerId aSender, const BodyEdit& aEdit) const
{
    return MovesSource(aSender, aEdit, m_world.item(aEdit.source.subject), Find(m_tracks, aEdit.source),
                       Available(aEdit.source));
}

uint32_t HostBodies::Space(SubjectId aCell) const
{
    // GeneratedCell already carries the worldspace. Never look it up as a local form number.
    const auto world = static_cast<uint32_t>(static_cast<uint64_t>(aCell) >> 32);
    if (world)
        return world < 0xff000000 ? world : 0;
    return m_pPort->Exterior(aCell);
}

void HostBodies::Install(BodyTrack aTrack, uint64_t aNow)
{
    const auto id = aTrack.latest.id;
    aTrack.latest.action = m_out.NewAction();
    if (id.life == LifeId{})
        for (auto& [_, viewer] : m_joined)
            viewer.receipts.erase(id);
    const bool placed = KeepsPlacement(aTrack);
    if (placed)
    {
        m_lastRest = aTrack.latest.action;
        m_placed[id] = m_lastRest;
    }
    m_world.follow(aTrack, true);
    // A rest after the joining save was captured must reach that arrival even if
    // its pose has been dropped by the time the player enters.
    if (placed)
        m_out.Publish(MessageFrom<NotifyBodyTrack>(aTrack));
    else
        m_out.Broadcast(MessageFrom<NotifyBodyTrack>(aTrack));
    if (aTrack.resting)
        m_flights.erase(id);
    else
        m_flights[id] = {aNow, id.life == LifeId{} ? Space(aTrack.latest.root.cell) : 0};
    if (EndsBody(aTrack))
    {
        m_tracks.erase(id);
        m_placed.erase(id);
    }
    else
        m_tracks[id] = std::move(aTrack);
}

void HostBodies::Edit(PlayerId aSender, const BodyEdit& aEdit, uint64_t aNow)
{
    const auto id = aEdit.sample.id;
    const auto hand = m_world.hand(aSender);
    BodyFacts facts{m_host, aSender, hand.eligible, hand.occupied, Moving(aSender, aEdit)};
    facts.dragging = Dragging(aSender);
    facts.barrier = RestBarrier(id, LastRest(id), m_trimmed);
    facts.latestRest = m_lastRest;
    if (const auto* joined = Find(m_joined, aSender))
        facts.joinedAt = joined->joinedAt;
    const auto* track = Find(m_tracks, id);
    if (id.life == LifeId{} && PlacedBody(id.subject))
    {
        facts.item = m_world.item(id.subject);
        track = CurrentFlight(track, facts.item);
        facts.parts = UsesKnownParts(track, aEdit.change)
                          ? track->latest.parts.size()
                          : LiveParts(m_pPort->Inspect(id.subject), aEdit.sample.root.cell);
    }
    else if (const auto* actor = m_world.actor(id.subject); actor && actor->body.life == id.life)
    {
        facts.dead = !actor->alive;
        facts.returning = m_returning.contains(id);
        facts.owner = BodyOwner(*actor, m_world.fallWriter(actor->body, actor->owner));
    }
    const auto answer = AnswerEdit(hand.life, facts, track, Available(id), aEdit);
    if (answer.install)
        return Install(*answer.install, aNow);
    m_out.SendTo(aSender, MessageFrom<NotifyBodyRefused>(id));
    if (answer.echo)
        m_out.SendTo(aSender, MessageFrom<NotifyBodyTrack>(*track));
}

void HostBodies::Answer(PlayerId aSender, BodyId aId, uint64_t aNow)
{
    const auto* track = Find(m_tracks, aId);
    switch (DecideRestQuery(aId, Available(aId), track))
    {
    case RestQuery::Refuse:
        break;
    case RestQuery::Echo:
        return m_out.SendTo(aSender, MessageFrom<NotifyBodyTrack>(*track));
    case RestQuery::Inspect:
        if (const auto next = GrantRest(m_pPort->Inspect(aId.subject), m_host, aNow))
            return Install(*next, aNow);
        break;
    }
    m_out.SendTo(aSender, MessageFrom<NotifyBodyRefused>(aId));
}

bool HostBodies::OnRequest(PlayerId aSender, const RequestMessage& aRequest, uint64_t aNow)
{
    if (!m_pPort)
        return false;
    if (const auto* root = MessageAs<RequestMotionEdit>(aRequest))
        return Tracking(root->sample.body);
    if (const auto* point = MessageAs<RequestActorSample>(aRequest))
        return Tracking(point->body);
    if (const auto* edit = MessageAs<RequestBodyEdit>(aRequest))
        Edit(aSender, *edit, aNow);
    else if (const auto* query = MessageAs<RequestBodyRest>(aRequest))
        Answer(aSender, *query, aNow);
    else if (const auto* sample = MessageAs<RequestBodySample>(aRequest))
    {
        auto* track = Find(m_tracks, sample->id);
        if (Available(sample->id) && AcceptBodySample(track, aSender, *sample))
        {
            Relay(*track, *sample, aNow);
            track->latest = *sample;
            m_world.follow(*track, false);
        }
    }
    else
        return false;
    return true;
}

void HostBodies::Relay(const BodyTrack& aTrack, const BodyPoint& aNext, uint64_t aNow)
{
    auto& flight = m_flights.at(aNext.id);
    flight.heard = aNow;
    switch (DecideRelay(aNext.phase, aTrack.writer, m_host, m_joined.size() > m_joined.count(m_host)))
    {
    case BodyRelay::Direct:
        return m_out.RelayPose(MessageFrom<NotifyBodySample>(aNext), aTrack.writer);
    case BodyRelay::Nobody:
        return;
    case BodyRelay::Budgeted:
        break;
    }
    const auto& last = aTrack.latest;
    auto& packet = flight.latest;
    packet = m_out.PackBody(MessageFrom<NotifyBodySample>(aNext));
    flight.positionEscapes = aNext.PositionEscapes();
    if (aTrack.writer != m_host)
        m_out.SendBodyTo(m_host, packet);
    for (auto& [player, viewer] : m_joined)
    {
        if (!BudgetsFor(player, aTrack.writer, m_host))
            continue;
        viewer.traffic.sampled.Add(packet.Size());
        viewer.receipts.try_emplace(last.id, BodyReceipt{last.tick, aNow, last.parts.front().position});
    }
}

void HostBodies::Flush(uint64_t aNow)
{
    std::vector<BodyCandidate> due;
    for (auto& [player, viewer] : m_joined)
    {
        if (viewer.receipts.empty())
            continue;
        const auto eye = m_world.viewer ? m_world.viewer(player) : std::nullopt;
        if (eye && eye->cell != viewer.cell)
        {
            viewer.cell = eye->cell;
            viewer.space = Space(eye->cell);
        }
        due.clear();
        std::erase_if(viewer.receipts, [&](const auto& entry) {
            const auto& [id, receipt] = entry;
            const auto* flight = Find(m_flights, id);
            if (!flight)
                return true;
            const auto& next = m_tracks.at(id).latest;
            if (next.tick > receipt.tick && NearBody(next, eye, flight->space, viewer.space))
                due.push_back({id, static_cast<uint32_t>(flight->latest.Size()), BodyPriority(receipt, next, aNow)});
            return false;
        });
        if (due.empty())
            continue;
        const auto batch = SelectBodies(viewer.budget, due, aNow);
        viewer.budget = batch.left;
        for (size_t i = 0; i < due.size(); ++i)
        {
            const auto& item = due[i];
            const auto& next = m_tracks.at(item.id).latest;
            auto& receipt = viewer.receipts.at(item.id);
            if (receipt.offered != next.tick)
            {
                receipt.offered = next.tick;
                viewer.traffic.budgeted.Add(item.bytes);
                if (i >= batch.count)
                    viewer.traffic.withheld.Add(item.bytes);
            }
            if (i >= batch.count)
                continue;
            const auto& flight = m_flights.at(item.id);
            if (m_out.SendBodyTo(player, flight.latest))
            {
                viewer.traffic.sent.Add(item.bytes);
                viewer.traffic.sentParts += next.parts.size();
                viewer.traffic.positionEscapes += flight.positionEscapes;
                receipt = {next.tick, aNow, next.parts.front().position};
            }
        }
    }
}

void HostBodies::Close(BodySample aSample)
{
    const auto writer = m_tracks.at(aSample.id).writer;
    Install(CloseFlight(std::move(aSample), writer, m_host), 0);
}

ActionId HostBodies::LastRest(BodyId aId) const
{
    const auto* last = Find(m_placed, aId);
    return last ? *last : ActionId{};
}

bool HostBodies::DropRest(const BodyTrack& aTrack, const BodyRead* apSeen)
{
    const auto id = aTrack.latest.id;
    switch (DecideRestFate(Find(m_tracks, id), aTrack, apSeen))
    {
    case RestFate::Keep:
        return false;
    case RestFate::Trim:
        m_trimmed = std::max(m_trimmed, aTrack.latest.action);
        m_placed.erase(id);
        break;
    case RestFate::Drop:
        break;
    }
    m_tracks.erase(id);
    return true;
}

void HostBodies::Tick(uint64_t aNow)
{
    if (const auto next = NextBodySweep(aNow, m_sweep))
    {
        m_sweep = *next;
        std::erase_if(m_returning, [&](BodyId aId) { return !Available(aId); });
        std::erase_if(m_placed, [&](const auto& aRow) { return !Available(aRow.first); });
        std::erase_if(m_tracks, [&](const auto& aRow) { return SweepsTrack(aRow.second, Available(aRow.first)); });
    }
    for (auto it = m_flights.begin(); it != m_flights.end();)
    {
        const auto current = it++;
        const auto& [id, flight] = *current;
        const auto& track = m_tracks.at(id);
        const auto hand = m_world.hand(track.writer);
        switch (DecideFlight(&track, {Available(id), hand.life, hand.eligible, flight.heard, aNow}))
        {
        case FlightStep::Keep:
            break;
        case FlightStep::Discard:
            m_tracks.erase(id);
            m_flights.erase(current);
            break;
        case FlightStep::Close:
            Close(track.latest);
            break;
        }
    }
    Flush(aNow);
}

void HostBodies::Leave(PlayerId aPlayer)
{
    m_joined.erase(aPlayer);
    for (auto it = m_flights.begin(); it != m_flights.end();)
    {
        const auto& track = m_tracks.at((it++)->first);
        if (ClosesOnLeave(track, aPlayer, Available(track.latest.id)))
            Close(track.latest);
    }
}

void HostBodies::Landed(const ActorRole& aActor)
{
    Retire(aActor.body);
    if (MarksReturn(aActor))
        m_returning.insert({aActor.body.actor, aActor.body.life});
}

void HostBodies::Retire(ActorLife aActor)
{
    const BodyId id{aActor.actor, aActor.life};
    m_returning.erase(id);
    m_tracks.erase(id);
    m_flights.erase(id);
    m_placed.erase(id);
}

std::vector<BodySample> HostBodies::PendingRests() const
{
    // The native image can precede application of a guest's rest. Carry that
    // correction with this file, even if it settles before admission.
    std::vector<BodySample> pending;
    for (const auto& [id, track] : m_tracks)
        if (SavesRest(track, Available(id)))
            pending.push_back(track.latest);
    return pending;
}

void HostBodies::WriteSnapshot(PlayerId aPlayer, ActionId aSave)
{
    m_joined[aPlayer] = Viewer{m_lastRest};
    for (const auto& [id, setting] : m_settings)
        if (SettingStands(setting, m_pPort->ModelOf(id)))
            m_out.SendTo(aPlayer, MessageFrom<NotifyBodySetting>(setting.value));
    for (const auto& [id, track] : m_tracks)
        if (SendsToArrival(track, aSave != ActionId{}, Available(id)))
            m_out.SendTo(aPlayer, MessageFrom<NotifyBodyTrack>(track));
}

void HostBodies::Settings(std::span<const ModelSetting> aSettings)
{
    std::erase_if(m_settings, [&](const auto& aRow) {
        if (SettingStands(aRow.second, m_pPort->ModelOf(aRow.first)))
            return false;
        m_out.Publish(MessageFrom<NotifyBodySetting>({aRow.first}));
        return true;
    });
    for (const auto& setting : aSettings)
    {
        const auto id = setting.value.object;
        const auto step = DecideSetting(setting, Find(m_settings, id), m_pPort->ModelOf(id));
        if (step == SettingStep::Ignore)
            continue;
        m_settings[id] = setting;
        if (step == SettingStep::TakeOver)
        {
            const BodyId body{id};
            m_tracks.erase(body);
            m_flights.erase(body);
            m_placed.erase(body);
        }
        m_out.Publish(MessageFrom<NotifyBodySetting>(setting.value));
    }
}

std::vector<BodySample> HostBodies::Snapshot() const
{
    std::vector<BodySample> samples;
    for (const auto& [id, track] : m_tracks)
        if (SavesBody(track, Available(id)))
            samples.push_back(track.latest);
    return samples;
}
} // namespace Coop
