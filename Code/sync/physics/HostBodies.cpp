#include <Messages/BodyMessages.h>
#include <Messages/PairMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <copy/HostActors.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/rules/Take.h>
#include <movement/HostMotion.h>
#include <physics/HostBodies.h>
#include <physics/rules/Authority.h>
#include <physics/rules/Observe.h>

namespace Coop
{
bool HostBodies::Dragging(PlayerId aPlayer) const
{
    return std::ranges::any_of(m_heard, [&](const auto& aRow) {
        const auto& track = m_tracks.at(aRow.first);
        return track.writer == aPlayer && track.dragger != ActorLife{};
    });
}

bool HostBodies::Tracking(ActorLife aActor) const
{
    return m_tracks.contains({aActor.actor, aActor.life});
}

bool HostBodies::Available(BodyId aId) const
{
    if (aId.life != LifeId{})
    {
        const auto* actor = m_actors.Role(aId.subject);
        return actor && actor->body.life == aId.life;
    }
    const auto* item = m_items.Object(aId.subject);
    const auto* track = Find(m_tracks, aId);
    return PlacedBody(aId.subject) &&
           (!item || (item->present && !item->grip && (!track || track->latest.action > item->pose.action)));
}

bool HostBodies::Moving(PlayerId aSender, const BodyEdit& aEdit) const
{
    if (const auto* item = m_items.Object(aEdit.source.subject);
        item && aEdit.source.life == LifeId{} && item->present && item->grip == Grip{aSender, aEdit.sourceAction})
        return true;
    const auto* source = Find(m_tracks, aEdit.source);
    return source && !source->resting && source->latest.action == aEdit.sourceAction && source->writer == aSender &&
           Available(aEdit.source);
}

void HostBodies::Install(BodyTrack aTrack, uint64_t aNow)
{
    const auto id = aTrack.latest.id;
    aTrack.latest.action = m_out.NewAction();
    if (aTrack.resting && id.life == LifeId{})
        m_placed[id.subject] = aTrack.latest.action;
    m_motion.FollowBody(aTrack, true);
    m_out.Broadcast(MessageFrom<NotifyBodyTrack>(aTrack));
    if (aTrack.resting)
        m_heard.erase(id);
    else
        m_heard[id] = aNow;
    if (aTrack.latest.phase == BodyPhase::Standing)
        m_tracks.erase(id);
    else
        m_tracks[id] = std::move(aTrack);
}

void HostBodies::Edit(PlayerId aSender, const BodyEdit& aEdit, uint64_t aNow)
{
    const auto id = aEdit.sample.id;
    const auto* player = m_items.FindPlayer(aSender);
    BodyFacts facts{m_host, aSender, Eligible(player, aEdit.player),
                    m_items.CarryingObject(aSender) || Dragging(aSender),
                    aEdit.change == BodyChange::Spread && Moving(aSender, aEdit)};
    const auto* track = Find(m_tracks, id);
    if (id.life == LifeId{} && PlacedBody(id.subject))
    {
        facts.item = m_items.Object(id.subject);
        if (const auto* last = Find(m_placed, id.subject))
            facts.barrier = *last;
        if (track && facts.item && facts.item->pose.action > track->latest.action)
            track = nullptr;
        if (track)
            facts.parts = track->latest.parts.size();
        else if (const auto seen = m_pPort->Inspect(id.subject);
                 seen && seen->sample.root.cell == aEdit.sample.root.cell)
            facts.parts = seen->sample.parts.size();
    }
    else if (const auto* actor = m_actors.Role(id.subject); actor && actor->body.life == id.life)
    {
        facts.dead = !actor->alive;
        facts.owner = facts.dead ? m_motion.FallWriter(actor->body, actor->owner) : actor->owner;
    }
    if (player && player->body == aEdit.player)
        if (const auto next = DecideBody(facts, track, aEdit))
            return Install(*next, aNow);
    m_out.SendTo(aSender, MessageFrom<NotifyBodyRefused>(id));
    if (track && Available(id))
        m_out.SendTo(aSender, MessageFrom<NotifyBodyTrack>(*track));
}

void HostBodies::Answer(PlayerId aSender, BodyId aId, uint64_t aNow)
{
    // A guest's local blast can move something the host never disturbed.
    if (aId.life == LifeId{} && Available(aId))
    {
        if (const auto* track = Find(m_tracks, aId))
            return m_out.SendTo(aSender, MessageFrom<NotifyBodyTrack>(*track));
        if (auto read = m_pPort->Inspect(aId.subject); read && ValidBody(read->sample))
        {
            read->sample.tick = aNow;
            if (InMotion(read->sample))
                return Install({read->sample, m_host}, aNow);
            return Install(SetDown(read->sample, m_host), aNow);
        }
    }
    m_out.SendTo(aSender, MessageFrom<NotifyBodyRefused>(aId));
}

bool HostBodies::OnRequest(PlayerId aSender, const RequestMessage& aRequest, uint64_t aNow)
{
    if (!m_pPort)
        return false;
    // Once bones own a life an older root-only packet cannot move it or steal the drag.
    if (MessageAs<RequestBodyDrag>(aRequest))
        return true;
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
            track->latest = *sample;
            m_heard[sample->id] = aNow;
            m_motion.FollowBody(*track, false);
            m_out.RelayPose(MessageFrom<NotifyBodySample>(*sample), aSender);
        }
    }
    else
        return false;
    return true;
}

void HostBodies::Close(BodySample aSample)
{
    if (aSample.phase == BodyPhase::Down || aSample.phase == BodyPhase::Rising)
    {
        aSample.parts.clear();
        aSample.phase = BodyPhase::Standing;
    }
    Install(SetDown(std::move(aSample), m_host), 0);
}

void HostBodies::Tick(uint64_t aNow)
{
    for (auto it = m_heard.begin(); it != m_heard.end();)
    {
        const auto [id, heard] = *it++;
        const auto& track = m_tracks.at(id);
        if (!Available(id))
        {
            m_tracks.erase(id);
            m_heard.erase(id);
            continue;
        }
        const bool lostHand =
            track.dragger != ActorLife{} && !Eligible(m_items.FindPlayer(track.writer), track.dragger);
        if (lostHand || (aNow > heard && aNow - heard > 2000))
            Close(track.latest);
    }
}

void HostBodies::Leave(PlayerId aPlayer)
{
    for (auto it = m_heard.begin(); it != m_heard.end();)
    {
        const auto& track = m_tracks.at((it++)->first);
        if (track.writer == aPlayer && Available(track.latest.id))
            Close(track.latest);
    }
}

void HostBodies::Retire(ActorLife aActor)
{
    const BodyId id{aActor.actor, aActor.life};
    m_tracks.erase(id);
    m_heard.erase(id);
}

void HostBodies::WriteSnapshot(PlayerId aPlayer)
{
    for (const auto& [id, setting] : m_settings)
        m_out.SendTo(aPlayer, MessageFrom<NotifyBodySetting>(setting));
    for (const auto& [id, track] : m_tracks)
        if (Available(id))
            m_out.SendTo(aPlayer, MessageFrom<NotifyBodyTrack>(track));
}

void HostBodies::Settings(std::span<const BodySetting> aSettings)
{
    for (const auto& setting : aSettings)
    {
        if (!ValidSetting(setting) || m_settings[setting.object] == setting)
            continue;
        ++m_revision;
        m_settings[setting.object] = setting;
        m_out.Broadcast(MessageFrom<NotifyBodySetting>(setting), m_host);
    }
}

std::vector<BodySetting> HostBodies::Settings() const
{
    std::vector<BodySetting> settings;
    for (const auto& [id, setting] : m_settings)
        settings.push_back(setting);
    return settings;
}

std::vector<BodySample> HostBodies::Snapshot() const
{
    std::vector<BodySample> samples;
    for (const auto& [id, track] : m_tracks)
        if (Available(id) && (track.latest.phase == BodyPhase::Loose || track.latest.phase == BodyPhase::Dead))
            samples.push_back(track.latest);
    return samples;
}

void HostBodies::Restore(std::span<const BodySample> aSamples, std::span<const BodySetting> aSettings)
{
    Settings(aSettings);
    for (const auto& [id, setting] : m_settings)
        m_out.SendTo(m_host, MessageFrom<NotifyBodySetting>(setting));
    for (auto sample : aSamples)
    {
        if (!Available(sample.id) || !ValidBody(sample))
            continue;
        const auto* actor = m_actors.Role(sample.id.subject);
        if (sample.phase != BodyPhase::Loose && (sample.phase != BodyPhase::Dead || !actor || actor->alive))
            continue;
        sample.tick = 0;
        Install(SetDown(std::move(sample), m_host), 0);
    }
}
} // namespace Coop
