#include <Messages/BodyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <core/rules/Body.h>
#include <physics/HostBodies.h>
#include <physics/rules/Authority.h>
#include <physics/rules/Keyframed.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>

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
    return m_tracks.contains(id) || m_placed.contains(id) || m_returning.contains(id);
}

bool HostBodies::Available(BodyId aId) const
{
    if (aId.life != LifeId{})
    {
        const auto* actor = m_world.actor(aId.subject);
        return actor && actor->body.life == aId.life;
    }
    const auto* item = m_world.item(aId.subject);
    const auto* track = Find(m_tracks, aId);
    return PlacedBody(aId.subject) &&
           (!item || (item->present && !item->grip && (!track || track->latest.action > item->pose.action)));
}

bool HostBodies::Moving(PlayerId aSender, const BodyEdit& aEdit) const
{
    if (const auto* item = m_world.item(aEdit.source.subject);
        item && aEdit.source.life == LifeId{} && item->present && item->grip == Grip{aSender, aEdit.sourceAction})
        return true;
    const auto* source = Find(m_tracks, aEdit.source);
    return source && !source->resting && source->latest.action == aEdit.sourceAction && source->writer == aSender &&
           Available(aEdit.source);
}

uint32_t HostBodies::Space(SubjectId aCell) const
{
    // GeneratedCell already carries the worldspace. Never look it up as a local form number.
    const auto world = static_cast<uint32_t>(static_cast<uint64_t>(aCell) >> 32);
    if (world)
        return world < 0xff000000 ? world : 0;
    return m_cells ? m_cells->Space(aCell).value_or(0) : 0;
}

void HostBodies::Install(BodyTrack aTrack, uint64_t aNow)
{
    const auto id = aTrack.latest.id;
    aTrack.latest.action = m_out.NewAction();
    if (id.life == LifeId{})
        for (auto& [_, viewer] : m_joined)
            viewer.receipts.erase(id);
    const bool placed = aTrack.resting && aTrack.latest.phase != BodyPhase::Standing;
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
    if (aTrack.latest.phase == BodyPhase::Standing)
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
    BodyFacts facts{m_host, aSender, hand.eligible, hand.occupied || Dragging(aSender),
                    aEdit.change == BodyChange::Spread && Moving(aSender, aEdit)};
    facts.barrier = LastRest(id);
    facts.latestRest = m_lastRest;
    if (id.life == LifeId{} && facts.barrier == ActionId{})
        facts.barrier = m_trimmed;
    if (const auto* joined = Find(m_joined, aSender))
        facts.joinedAt = joined->joinedAt;
    const auto* track = Find(m_tracks, id);
    if (id.life == LifeId{} && PlacedBody(id.subject))
    {
        facts.item = m_world.item(id.subject);
        if (track && facts.item && facts.item->pose.action > track->latest.action)
            track = nullptr;
        // A new claim needs today's dynamic model even if a stream exists.
        // A writer can still close its flight while the host's cell is unloaded.
        if (track && aEdit.change == BodyChange::Rest)
            facts.parts = track->latest.parts.size();
        else if (const auto seen = m_pPort->Inspect(id.subject);
                 seen && seen->sample.root.cell == aEdit.sample.root.cell)
            facts.parts = seen->sample.parts.size();
    }
    else if (const auto* actor = m_world.actor(id.subject); actor && actor->body.life == id.life)
    {
        facts.dead = !actor->alive;
        facts.returning = m_returning.contains(id);
        facts.owner = facts.dead ? m_world.fallWriter(actor->body, actor->owner) : actor->owner;
    }
    if (hand.life != ActorLife{} && hand.life == aEdit.player)
    {
        facts.indoors = track && Indoors(m_cells, track->latest.root.cell, aEdit.sample.root.cell);
        if (const auto next = DecideBody(facts, track, aEdit))
            return Install(*next, aNow);
    }
    m_out.SendTo(aSender, MessageFrom<NotifyBodyRefused>(id));
    if (track && Available(id))
        m_out.SendTo(aSender, MessageFrom<NotifyBodyTrack>(*track));
}

// Every game takes the body as the host has it: resting, or on its way.
bool HostBodies::Tell(BodyId aId, uint64_t aNow)
{
    auto read = m_pPort->Inspect(aId.subject);
    if (!read || !ValidBody(read->sample))
        return false;
    read->sample.tick = aNow;
    Install(InMotion(read->sample) ? BodyTrack{read->sample, m_host} : SetDown(read->sample, m_host), aNow);
    return true;
}

void HostBodies::Answer(PlayerId aSender, BodyId aId, uint64_t aNow)
{
    // A guest's local blast can move something the host never disturbed.
    if (aId.life == LifeId{} && Available(aId))
    {
        if (const auto* track = Find(m_tracks, aId))
            return m_out.SendTo(aSender, MessageFrom<NotifyBodyTrack>(*track));
        if (Tell(aId, aNow))
            return;
        m_owed.insert(aId);
    }
    m_out.SendTo(aSender, MessageFrom<NotifyBodyRefused>(aId));
}

void HostBodies::AnswerLate(uint64_t aNow)
{
    std::erase_if(m_owed, [&](BodyId aId) { return !Available(aId) || m_tracks.contains(aId) || Tell(aId, aNow); });
}

bool HostBodies::OnRequest(PlayerId aSender, const RequestMessage& aRequest, uint64_t aNow)
{
    if (!m_pPort)
        return false;
    // Once bones own a life, an older root-only packet cannot move it.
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
        if (Available(sample->id) &&
            AcceptBodySample(track, aSender, *sample,
                             track && Indoors(m_cells, track->latest.root.cell, sample->root.cell)))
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
    if (aNext.phase != BodyPhase::Loose)
        return m_out.RelayPose(MessageFrom<NotifyBodySample>(aNext), aTrack.writer);
    if (aTrack.writer == m_host && (m_joined.empty() || (m_joined.size() == 1 && m_joined.contains(m_host))))
        return;
    const auto& last = aTrack.latest;
    auto& packet = flight.latest;
    packet = m_out.PackBody(MessageFrom<NotifyBodySample>(aNext));
    flight.positionEscapes = aNext.PositionEscapes();
    if (aTrack.writer != m_host)
        m_out.SendBodyTo(m_host, packet);
    for (auto& [player, viewer] : m_joined)
    {
        if (player == m_host || player == aTrack.writer)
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
    if (aSample.phase == BodyPhase::Down)
    {
        const auto owner = m_tracks.at(aSample.id).writer;
        return Install(SetDown(std::move(aSample), owner), 0);
    }
    if (aSample.phase == BodyPhase::Rising)
    {
        aSample.parts.clear();
        aSample.phase = BodyPhase::Standing;
    }
    Install(SetDown(std::move(aSample), m_host), 0);
}

ActionId HostBodies::LastRest(BodyId aId) const
{
    const auto* last = Find(m_placed, aId);
    return last ? *last : ActionId{};
}

bool HostBodies::DropRest(const BodyTrack& aTrack, const BodyRead* apSeen)
{
    const auto& sample = aTrack.latest;
    const auto* current = Find(m_tracks, sample.id);
    if (!current || !current->resting || current->latest.action != sample.action)
        return false;
    // The native save supplies a confirmed loose placement. Keep a corpse's bones
    // while loaded, then let its next appearance start from the real ragdoll.
    if (sample.phase == BodyPhase::Loose)
    {
        if (apSeen && (apSeen->held || !SamePose(apSeen->sample, sample)))
            return false;
        m_trimmed = std::max(m_trimmed, sample.action);
        m_placed.erase(sample.id);
    }
    else if (sample.phase != BodyPhase::Dead || apSeen)
        return false;
    m_tracks.erase(sample.id);
    return true;
}

void HostBodies::Tick(uint64_t aNow)
{
    if (aNow >= m_sweep)
    {
        m_sweep = aNow + 1000;
        std::erase_if(m_returning, [&](BodyId aId) { return !Available(aId); });
        std::erase_if(m_placed, [&](const auto& aRow) { return !Available(aRow.first); });
        std::erase_if(m_tracks, [&](const auto& aRow) { return aRow.second.resting && !Available(aRow.first); });
    }
    for (auto it = m_flights.begin(); it != m_flights.end();)
    {
        const auto current = it++;
        const auto& [id, flight] = *current;
        if (!Available(id))
        {
            m_tracks.erase(id);
            m_flights.erase(current);
            continue;
        }
        const auto& track = m_tracks.at(id);
        const auto hand = m_world.hand(track.writer);
        const bool lostHand = track.dragger != ActorLife{} && (!hand.eligible || hand.life != track.dragger);
        if (lostHand || (aNow > flight.heard && aNow - flight.heard > 2000))
            Close(track.latest);
    }
    Flush(aNow);
}

void HostBodies::Leave(PlayerId aPlayer)
{
    m_joined.erase(aPlayer);
    for (auto it = m_flights.begin(); it != m_flights.end();)
    {
        const auto& track = m_tracks.at((it++)->first);
        if (track.writer == aPlayer && Available(track.latest.id))
            Close(track.latest);
    }
}

void HostBodies::Landed(const ActorRole& aActor)
{
    Retire(aActor.body);
    // The restored root already owns the destination. Until Stand replaces the
    // life, even a fresh request can still name an apparently draggable corpse.
    if (!aActor.alive)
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
        if (track.resting && track.latest.phase == BodyPhase::Loose && Available(id))
            pending.push_back(track.latest);
    return pending;
}

void HostBodies::WriteSnapshot(PlayerId aPlayer, ActionId aSave)
{
    m_joined[aPlayer] = Viewer{m_lastRest};
    for (const auto& [id, setting] : m_settings)
        if (setting.model && m_pPort->ModelOf(id) == setting.model)
            m_out.SendTo(aPlayer, MessageFrom<NotifyBodySetting>(setting.value));
    for (const auto& [id, track] : m_tracks)
        // A file carries pending loose rests. Publish queued every rest after
        // capture. Live writers and actor copies still need their current pose.
        if ((aSave == ActionId{} || !track.resting || id.life != LifeId{}) && Available(id))
            m_out.SendTo(aPlayer, MessageFrom<NotifyBodyTrack>(track));
}

void HostBodies::Settings(std::span<const ModelSetting> aSettings, uint64_t aNow)
{
    for (const auto& setting : aSettings)
    {
        const auto id = setting.value.object;
        const auto model = m_pPort->ModelOf(id);
        // Only a keyframe outlives the 3D it was set on.
        if (!ValidSetting(setting.value) || !setting.model || (model != setting.model && setting.value.motion != 4))
            continue;
        // The script's command again: keep the place already sent with it.
        if (const auto* known = Find(m_settings, id);
            known && known->model == setting.model && SameCommand(known->value, setting.value))
            continue;
        m_settings[id] = setting;
        if (setting.value.motion == 4)
        {
            // A script now owns the transform. No old writer or timeout may
            // move the reference when the script makes it dynamic again.
            const BodyId body{id};
            m_tracks.erase(body);
            m_flights.erase(body);
            m_placed.erase(body);
        }
        m_out.Publish(MessageFrom<NotifyBodySetting>(setting.value));
    }
    std::erase_if(m_settings, [&](auto& aRow) {
        auto& [id, setting] = aRow;
        const auto* item = m_world.item(id);
        const bool taken = item && !item->present;
        const auto model = m_pPort->ModelOf(id);
        if (model == setting.model && !taken)
            return false;
        const auto step = AfterNew3D(setting.value.motion, m_pPort->KeyframedPlace(id).has_value(),
                                     m_pPort->Inspect(id).has_value(), taken);
        const bool waited = setting.model == 0;
        setting.model = step == SettingStep::Wait ? 0 : model;
        if (step == SettingStep::Hold || (step == SettingStep::Wait && waited))
            return false;
        // Without a 3D the item may be on its way or taken: no game holds it meanwhile.
        setting.value = {id, setting.value.motion};
        m_out.Publish(MessageFrom<NotifyBodySetting>({id, step == SettingStep::Free ? 1u : 0u}));
        // The move's own mark can pass before the new 3D is there to be read, so its place is told here.
        if (const BodyId body{id}; step == SettingStep::Free && Available(body) && !m_tracks.contains(body))
            Tell(body, aNow);
        return step != SettingStep::Wait;
    });
    for (auto& [id, setting] : m_settings)
        if (const auto pose = PlaceToSend(setting.value, m_tracks.contains(BodyId{id}), m_pPort->KeyframedPlace(id)))
        {
            setting.value.place = pose->place;
            setting.value.parts = pose->parts;
            m_out.Publish(MessageFrom<NotifyBodySetting>(setting.value));
        }
}

std::vector<BodySample> HostBodies::Snapshot() const
{
    std::vector<BodySample> samples;
    for (const auto& [id, track] : m_tracks)
        if (Available(id) && (track.latest.phase == BodyPhase::Loose || track.latest.phase == BodyPhase::Dead))
            samples.push_back(track.latest);
    return samples;
}
} // namespace Coop
