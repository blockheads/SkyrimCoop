#include <Messages/BodyMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <physics/Bodies.h>
#include <physics/HostBodies.h>
#include <physics/rules/Authority.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Pile.h>
#include <physics/rules/Playback.h>

namespace Coop
{
const BodyTrack* Bodies::Current(BodyId aId) const
{
    const auto* play = Find(m_playing, aId);
    return play ? &play->track : nullptr;
}

void Bodies::Forget(BodyId aId)
{
    if (m_playing.erase(aId) && aId.life == LifeId{})
        m_clock.Retire(aId.subject);
    m_watch.erase(aId);
}

void Bodies::OnItem(const LooseItem& aItem)
{
    const BodyId id{aItem.object};
    if (!aItem.present)
    {
        Forget(id);
        m_items.erase(id.subject);
        return;
    }
    const auto* prior = Find(m_items, id.subject);
    if (aItem.grip)
        Forget(id);
    else if (prior && prior->writer != PlayerId{} && prior->action == aItem.pose.action)
    {
        // Inventory has already freed the mouse springs. The former carrier now
        // samples the real flight, including any impulse delivered on release.
        auto& watch = m_watch[id];
        watch.released = prior->writer == m_session.Local();
        watch.remoteRelease = !watch.released;
    }
    if (aItem.grip)
        m_items[id.subject] = *aItem.grip;
    else
        m_items.erase(id.subject);
}

void Bodies::Track(const BodyTrack& aTrack, uint64_t aNow)
{
    const auto id = aTrack.latest.id;
    if (!ValidBody(aTrack.latest))
        return;
    if (const auto* old = Current(id); old && old->latest.action > aTrack.latest.action)
        return;
    if (id.life == LifeId{})
    {
        if (m_items.contains(id.subject))
            return;
        if (aTrack.resting)
            m_lastRest = std::max(m_lastRest, aTrack.latest.action);
    }
    const auto* previous = Find(m_playing, id);
    const bool alreadyDown = previous && previous->knocked && aTrack.latest.phase == BodyPhase::Rising;
    bool refused = previous && previous->track.dragger != ActorLife{} &&
                   previous->track.writer == m_session.Local() && aTrack.dragger != previous->track.dragger;
    const auto* pending = Find(m_watch, id);
    const uint8_t placements = pending ? pending->placements : 0;
    refused |= pending && pending->refused;
    Forget(id);
    if (placements)
        m_watch[id].placements = placements;
    m_landed.erase(id);
    // A refusal names the body. A matching, current grant names its actual holder.
    if (refused && !(aTrack.dragger != ActorLife{} && aTrack.writer == m_session.Local()))
        m_watch[id].refused = true;
    auto& play = m_playing[id];
    play.track = aTrack;
    play.knocked = alreadyDown;
    play.anchor = play.sent = aTrack.latest;
    auto point = aTrack.latest;
    if (!aTrack.resting)
        point.tick = m_clock.Observe(id.subject, aTrack.writer, {point.tick}, aNow, false).value;
    play.points.push_back(std::move(point));
}

void Bodies::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow)
{
    if (!m_pPort)
        return;
    if (const auto* track = MessageAs<NotifyBodyTrack>(aNotice))
        Track(*track, aNow);
    else if (const auto* sample = MessageAs<NotifyBodySample>(aNotice))
    {
        auto* play = Find(m_playing, sample->id);
        if (!play || !AcceptBodySample(&play->track, play->track.writer, *sample))
            return;
        play->track.latest = *sample;
        auto& point = play->points.emplace_back(*sample);
        point.tick = m_clock.Observe(sample->id.subject, play->track.writer, {point.tick}, aNow, true).value;
        if (play->points.size() > 64)
            play->points.pop_front();
    }
    else if (const auto* refused = MessageAs<NotifyBodyRefused>(aNotice))
    {
        auto& watch = m_watch[*refused];
        watch.waiting = false;
        // Release and the first flight can arrive before the host's pinned copy
        // has been freed between frames. Retry only that short, identified throw.
        watch.released &= aNow - std::min(aNow, watch.first.tick) < 500;
        watch.refused = true;
    }
    else if (const auto* state = MessageAs<NotifyMotionState>(aNotice))
    {
        const BodyId id{state->latest.body.actor, state->latest.body.life};
        if (const auto* current = Current(id); current && state->latest.action > current->latest.action)
        {
            // A landing replaces the falling body with a restored (tick zero)
            // root. A normal writer change also supplies its new body track.
            if (state->resting && !state->latest.tick && current->latest.phase == BodyPhase::Dead)
                m_landed.insert(id);
            const bool dropped = current->writer == m_session.Local() && current->dragger != ActorLife{} &&
                                 current->dragger != state->driver;
            Forget(id);
            if (dropped)
                m_watch[id].refused = true;
        }
    }
    else if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        const BodyId id{retired->actor, retired->life};
        m_landed.erase(id);
        Forget(id);
    }
    else if (const auto* item = MessageAs<NotifyLooseItem>(aNotice))
        OnItem(*item);
    else if (const auto* taken = MessageAs<NotifyTaken>(aNotice))
        OnItem({taken->object});
    else if (const auto* setting = MessageAs<NotifyBodySetting>(aNotice))
    {
        if (!setting->motion)
            m_settings.erase(setting->object);
        else if (ValidSetting(*setting))
        {
            if (setting->motion == 4)
                Forget({setting->object});
            m_settings[setting->object] = {*setting};
            m_newSetting = true;
        }
    }
}

bool Bodies::Owner(const CopyView& aActors, const BodyRoot& aMotion, const BodySample& aSample) const
{
    const auto* row = Find(aActors.actors, aSample.id.subject);
    const ActorLife life{aSample.id.subject, aSample.id.life};
    if (!row || row->record.actor.body != life || row->record.actor.state.dead != (aSample.phase == BodyPhase::Dead))
        return false;
    if (aSample.phase == BodyPhase::Dead)
        if (const auto* root = aMotion(life.actor); root && root->latest.body == life)
            return root->writer == aActors.here;
    return row->record.owner == aActors.here;
}

std::optional<Grip> Bodies::Moving(BodyId aId) const
{
    if (aId.life == LifeId{})
        if (const auto* item = Find(m_items, aId.subject); item && item->writer != PlayerId{})
            return *item;
    if (const auto* track = Current(aId); track && !track->resting)
        return Grip{track->writer, track->latest.action};
    return {};
}

void Bodies::Record(Playback& aPlay, const BodySample& aSample, ActorLife aPlayer)
{
    if (!SamePose(aPlay.anchor, aSample))
        aPlay.anchor = aSample;
    const auto& track = aPlay.track;
    if (track.dragger == ActorLife{} && (aSample.phase == BodyPhase::Down || aSample.phase == BodyPhase::Dead) &&
        QuietBody(aPlay.anchor, aSample))
    {
        m_session.Send(MessageFrom<RequestBodyEdit>({BodyChange::Rest, aPlayer, aSample}));
        m_watch[aSample.id].waiting = true;
    }
    else if (SendBody(aPlay.sent, aSample))
    {
        m_session.SendPose(MessageFrom<RequestBodySample>(aSample));
        aPlay.sent = aPlay.track.latest = aSample;
    }
}

void Bodies::RestPiles(const BodyScene& aScene, const CopyView& aActors, uint64_t aNow)
{
    std::map<BodyId, PileMember> members;
    for (const auto& [id, read] : aScene.reads)
    {
        if (id.life != LifeId{} || read.held)
            continue;
        auto* play = Find(m_playing, id);
        if (!play || play->track.resting || play->track.writer != aActors.here)
            continue;
        const auto* watch = Find(m_watch, id);
        if (!watch || watch->waiting || !SamePose(play->anchor, read.sample))
            continue;
        if (read.touched)
            play->touched = aNow;
        members.emplace(id, PileMember{play->anchor.tick, play->touched, read.contacts});
    }
    for (auto id : ReadyPiles(members, aNow))
    {
        auto sample = aScene.reads.at(id).sample;
        sample.action = m_playing.at(id).track.latest.action;
        sample.tick = aNow;
        m_session.Send(MessageFrom<RequestBodyEdit>({BodyChange::Rest, aActors.local, sample}));
        m_watch.at(id).waiting = true;
    }
}

bool Bodies::WaitForSource(const BodyScene& aScene, const BodyRead& aRead, Watch& aWatch, BodyEdit& aEdit) const
{
    // The solver can move a plate before the reliable release and the
    // bucket's free-flight grant return. Do not apply the plate's old rest.
    const auto here = m_session.Local();
    const auto now = aEdit.sample.tick;
    for (auto other : aRead.contacts)
    {
        const auto* seen = Find(aScene.reads, other);
        const auto* pending = Find(m_watch, other);
        const auto grip = Moving(other);
        const bool ours = grip && grip->writer == here;
        if (ours && (!m_items.contains(other.subject) || (seen && seen->held)))
        {
            aEdit.source = other;
            aEdit.sourceAction = grip->action;
            return false;
        }
        if (aWatch.landing == BodyId{} && (ours || (pending && pending->released) || (seen && seen->touched)))
        {
            aWatch.landing = other;
            aWatch.waitUntil = now + 500;
        }
    }
    if (now >= aWatch.waitUntil)
        return false;
    const auto flight = Moving(aWatch.landing);
    if (!flight || flight->writer != here || m_items.contains(aWatch.landing.subject))
        return true;
    aEdit.source = aWatch.landing;
    aEdit.sourceAction = flight->action;
    return false;
}

void Bodies::Read(const CopyView& aActors, const BodyRoot& aMotion, const BodyRead& aRead, const BodyScene& aScene,
                  uint64_t aNow, const LooseItem* apItem, ActionId aLast, BodyCommand& aCommand)
{
    auto sample = aRead.sample;
    const auto id = sample.id;
    const bool loose = id.life == LifeId{};
    if (!ValidBody(sample) || (apItem && !apItem->present))
        return;
    if (apItem && apItem->grip)
    {
        aCommand.group = apItem->grip->writer == aActors.here ? BodyGroup::Moving : BodyGroup::Played;
        if (aCommand.group == BodyGroup::Played)
        {
            aCommand.supported = true;
            SupportHold(aCommand, aRead, apItem->pose);
        }
        return;
    }
    aCommand.followNode = aRead.nodeBehind && !aRead.held;
    auto* play = Find(m_playing, id);
    const auto* track = Current(id);
    sample.action = track ? track->latest.action : aLast;
    if (loose && (!track || track->resting))
        sample.action = std::max(m_lastRest, apItem ? apItem->pose.action : ActionId{});
    sample.tick = aNow;
    auto& watch = m_watch[id];
    const bool host = aActors.host == aActors.here;
    if (watch.waiting && !(host && loose && aRead.placed))
        return;
    if (play && track->resting && track->writer == aActors.here && track->latest.phase == BodyPhase::Down)
    {
        // The real actor's timer still owns its get-up. A resumed writer can
        // wake from the last acknowledged pose without replaying it locally.
        play->model = aRead.model;
        play->settled = true;
    }
    if (watch.refused && aRead.held)
    {
        aCommand.release = !loose;
        return;
    }
    watch.refused = false;
    if (watch.first.id != id)
        watch.first = sample;
    if (watch.remoteRelease && !aRead.touched && aNow - std::min(aNow, watch.first.tick) < 500)
        return;
    if (track && track->latest.phase == BodyPhase::Standing)
        return Present(*play, aRead, aCommand, aNow);
    const bool moved = play && track->resting
                           ? !SamePose(play->anchor, sample, 1.f, 0.05f)
                           : InMotion(sample) || !SamePose(watch.first, sample);
    BodyEdit edit{{}, aActors.local, sample};
    if (loose && moved && !aRead.touched && !aRead.placed && !watch.released && (!track || track->resting) &&
        WaitForSource(aScene, aRead, watch, edit))
        return;
    const bool owner = !loose && Owner(aActors, aMotion, sample);
    const bool settling = play && track->resting &&
                          ((!play->settled && !play->confirmed) || aRead.model != play->model);
    const BodyObservation facts{aActors.here, host, owner, watch.released, moved, !track, settling,
                                edit.sourceAction != ActionId{}};
    auto change = ObserveBody(aRead, track, facts);
    // Console setpos can write x, y and z on successive frames. Sample at the
    // end of that burst. A continuous script still advances every three frames.
    if (aRead.placed && change == BodyChange::Place && ++watch.placements < 3)
        return;
    if (watch.placements && !aRead.held)
    {
        watch.placements = 0;
        change = BodyChange::Place;
    }
    if (change)
    {
        edit.change = *change;
        watch.waiting = true;
        m_session.Send(MessageFrom<RequestBodyEdit>(edit));
        return;
    }
    if (!track)
    {
        if (loose && !host && !aRead.held && (moved || aRead.changed))
        {
            watch.waiting = true;
            m_session.Send(MessageFrom<RequestBodyRest>(id));
        }
        else if (!loose || (!aRead.awake && aNow >= watch.first.tick && aNow - watch.first.tick >= 1000))
            m_watch.erase(id);
        return;
    }
    if (!track->resting && track->writer == aActors.here)
    {
        aCommand.group = BodyGroup::Moving;
        if (sample.phase == track->latest.phase && sample.parts.size() == track->latest.parts.size())
            Record(*play, sample, aActors.local);
        return;
    }
    if (aRead.held)
    {
        aCommand.release = !loose;
        return;
    }
    const bool viewer = loose ? !host : !owner;
    if (track->resting && play->settled && viewer && moved)
    {
        // A misplaced wake on the same model should converge without a second teleport.
        play->settled = false;
        play->started = aNow;
        play->placed = true;
    }
    if (settling || !track->resting || !play->settled)
        Present(*play, aRead, aCommand, aNow);
    else if (viewer && track->latest.phase == BodyPhase::Down)
        aCommand.knock = ReplayKnock(sample.phase, BodyPhase::Down, play->knocked);
    if (track->resting && play->settled)
        m_watch.erase(id);
}

void Bodies::Present(Playback& aPlay, const BodyRead& aRead, BodyCommand& aCommand, uint64_t aNow)
{
    const auto& track = aPlay.track;
    const bool first = !aPlay.model || aRead.model != aPlay.model;
    if (first)
    {
        aPlay.started = aNow;
        aPlay.model = aRead.model;
        aPlay.placed = aPlay.confirmed = aPlay.settled = false;
        // Standing replaces the first bone's identity with the scene node.
        // A late viewer may start a get-up once, even across this change.
        if (track.latest.phase != BodyPhase::Rising)
            aPlay.knocked = false;
    }
    const auto phase = aRead.sample.phase;
    aCommand.knock = ReplayKnock(phase, track.latest.phase, aPlay.knocked);
    if (aCommand.knock == KnockStep::Knock || phase == BodyPhase::Down || phase == BodyPhase::Rising)
        aPlay.knocked = true;
    if (track.latest.phase == BodyPhase::Standing)
    {
        aPlay.settled = phase == BodyPhase::Standing;
        return;
    }
    if (phase == BodyPhase::Standing || (phase == BodyPhase::Dead) != (track.latest.phase == BodyPhase::Dead))
        return;
    auto& points = aPlay.points;
    while (points.size() >= 2 && points[1].tick <= m_clock.Tick())
        points.pop_front();
    const auto goal = points.size() == 1 ? points.front() : BodyAt(points[0], points[1], m_clock.Tick());
    if (aRead.sample.root.cell != goal.root.cell || aRead.sample.parts.size() != goal.parts.size())
        return;
    const auto elapsed = aNow - std::min(aNow, aPlay.started);
    aCommand.write = FollowGroup(aRead, goal, first, track.resting, aPlay.placed, elapsed);
    if (!track.resting)
        aCommand.group = BodyGroup::Played;
    if (aCommand.write == BodyWrite::Steer)
    {
        const float frame = static_cast<float>(aNow - std::min(aNow, m_previous)) / 1000.f;
        aCommand.parts = SteerGroup(aRead.sample, goal, frame);
    }
    else if (aCommand.write == BodyWrite::Place || aCommand.write == BodyWrite::PlaceAsleep)
    {
        aCommand.root = goal.root;
        aCommand.parts = goal.parts;
        aPlay.placed = true;
    }
    else if (track.resting && aCommand.write == BodyWrite::Sleep)
    {
        // Havok can decline to sleep an occupied island. A new touch already
        // has the right pose and must not wait for that neighbor to stop.
        aPlay.placed = aPlay.confirmed = true;
    }
    else if (track.resting && aCommand.write == BodyWrite::None)
    {
        aPlay.anchor = aRead.sample;
        aPlay.settled = true;
    }
}

void Bodies::BetweenFrames(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                           const BodyRoot& aMotion, const std::map<SubjectId, LooseItem>& aItems,
                           HostBodies* apHost, uint64_t aNow)
{
    if (!m_pPort)
        return;
    if (!m_session.AcceptingInput())
        return m_pPort->Present({});
    std::vector<BodyId> ids, sleeping;
    const bool poll = aNow >= m_poll;
    if (!apHost && (poll || m_newSetting))
    {
        // SetMotionType is a script command, not an update to repeat on the same 3D.
        m_newSetting = false;
        for (auto& [id, setting] : m_settings)
        {
            const auto model = m_pPort->ModelOf(id);
            if (!model || (model != setting.model && m_pPort->SetMotion(setting.value)))
                setting.model = model;
        }
    }
    for (const auto& [id, play] : m_playing)
        if ((!play.settled && !play.unloaded) || poll)
            ids.push_back(id);
        else if (play.track.latest.phase == BodyPhase::Dead)
            sleeping.push_back(id);
    for (const auto& [id, watch] : m_watch)
        if (!m_playing.contains(id) || ((watch.placements || watch.landing != BodyId{}) && !poll))
            ids.push_back(id);
    for (const auto& [id, grip] : m_items)
        if (grip.writer != PlayerId{})
            ids.push_back({id});
    const auto scene = m_pPort->Read(aActors, aSources, ids, sleeping);
    if (!scene.observed)
        return m_pPort->Present({});
    if (poll)
        m_poll = aNow + 1000;
    if (apHost && (poll || !scene.settings.empty()))
        apHost->Settings(scene.settings);
    const auto stopped = [&](BodyId aId) {
        if (aId.life == LifeId{})
            return false;
        const auto* actor = Find(aActors.actors, aId.subject);
        return m_landed.contains(aId) || aActors.retired.contains({aId.subject, aId.life}) ||
               (actor && actor->record.actor.body.life != aId.life);
    };
    std::vector<BodyCommand> commands;
    if (scene.grabbedActor && stopped(*scene.grabbedActor))
        commands.push_back({.id = *scene.grabbedActor, .release = true});
    for (const auto& [id, read] : scene.reads)
    {
        if (stopped(id))
            continue;
        BodyCommand command{id};
        if (auto* play = Find(m_playing, id))
            play->unloaded = false;
        const auto* item = id.life == LifeId{} ? Find(aItems, id.subject) : nullptr;
        const auto last = apHost && id.life != LifeId{} ? apHost->LastRest(id) : ActionId{};
        Read(aActors, aMotion, read, scene, aNow, item, last, command);
        if (command.group != BodyGroup::Original || command.knock != KnockStep::None || command.release ||
            command.followNode || command.write != BodyWrite::None)
            commands.push_back(std::move(command));
    }
    RestPiles(scene, aActors, aNow);
    if (poll)
    {
        std::erase_if(m_watch, [&](const auto& aRow) { return !scene.reads.contains(aRow.first); });
        for (auto& [id, play] : m_playing)
            if (!scene.reads.contains(id) && !play.settled && play.track.resting)
                play.unloaded = true;
    }
    std::erase_if(m_playing, [&](const auto& aRow) {
        const auto& [id, play] = aRow;
        if (!play.settled)
            return false;
        if (play.track.latest.phase == BodyPhase::Standing)
        {
            m_watch.erase(id);
            return true;
        }
        if (!poll || m_watch.contains(id))
            return false;
        const auto* seen = Find(scene.reads, id);
        if (!apHost)
            return !seen && id.life == LifeId{};
        if (!apHost->DropRest(play.track, seen))
            return false;
        // No new activation is guaranteed while an island is awake.
        if (seen && seen->awake && id.life == LifeId{})
            m_watch[id].first = play.track.latest;
        return true;
    });
    m_pPort->Present(commands);
    m_previous = aNow;
}

void Bodies::Clear(bool aReplaced)
{
    if (m_pPort)
        m_pPort->Clear(aReplaced);
}
} // namespace Coop
