#include <Messages/BodyMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <core/rules/Body.h>
#include <core/rules/Location.h>
#include <physics/Bodies.h>
#include <physics/HostBodies.h>
#include <physics/rules/Authority.h>
#include <physics/rules/Keyframed.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Pile.h>
#include <physics/rules/Playback.h>

namespace Coop
{
const BodyTrack* Bodies::Current(BodyId aId) const
{
    const auto* body = Find(m_bodies, aId);
    return body && body->play ? &body->play->track : nullptr;
}

void Bodies::Forget(BodyId aId)
{
    if (m_bodies.erase(aId) && aId.life == LifeId{})
        m_clock.Retire(aId.subject);
}

void Bodies::OnItem(const LooseItem& aItem, uint64_t aNow)
{
    const BodyId id{aItem.object};
    if (!aItem.present)
    {
        Forget(id);
        m_items.erase(id.subject);
        return;
    }
    const auto* prior = Find(m_items, id.subject);
    // Another game's hold ends the record once it plays here (PlaysHold). A grip sent again is no release.
    if (aItem.grip)
    {
        if (aItem.grip->writer == m_session.Local())
            Forget(id);
    }
    else if (prior && prior->writer != PlayerId{} && prior->action == aItem.pose.action)
    {
        // Inventory has already freed the mouse springs. The former carrier now
        // samples the real flight, including any impulse delivered on release.
        const auto side = prior->writer == m_session.Local() ? BodyStage::ReleasedHere : BodyStage::ReleasedAway;
        m_bodies[id].watch = {side, {}, aNow + kReleaseTailMs};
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
    auto& body = m_bodies[id];
    const auto* previous = Current(id);
    const bool alreadyDown = body.play && body.play->knocked && aTrack.latest.phase == BodyPhase::Rising;
    const auto reached = ReachedTrack(body.play ? body.play->reached : 0,
                                      previous ? &previous->latest : nullptr, aTrack.latest);
    const bool dropped = previous && previous->dragger != ActorLife{} && previous->writer == m_session.Local() &&
                         aTrack.dragger != previous->dragger;
    if (previous && id.life == LifeId{})
        m_clock.Retire(id.subject);
    m_landed.erase(id);
    body.watch = AfterGrant(body.watch, body.anchor.tick, aTrack, dropped, m_session.Local());
    if (!PendingAxis(body.watch.stage) && body.watch.stage != BodyStage::AwaitingPlacement)
        body.anchor = aTrack.latest;
    auto& play = body.play.emplace(Playback{.track = aTrack, .reached = reached, .knocked = alreadyDown});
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
        auto* body = Find(m_bodies, sample->id);
        auto* play = body && body->play ? &*body->play : nullptr;
        if (!play || !AcceptBodySample(&play->track, play->track.writer, *sample,
                                       Indoors(m_cells, play->track.latest.root.cell, sample->root.cell)))
            return;
        if (BackInRange(play->track.latest, *sample))
        {
            // Its copy takes the flight up where the body is now, as a new 3D model does.
            play->points.clear();
            play->model = 0;
        }
        play->reached = ReachedTrack(play->reached, &play->track.latest, *sample);
        play->track.latest = *sample;
        auto point = *sample;
        point.tick = m_clock.Observe(sample->id.subject, play->track.writer, {point.tick}, aNow, true).value;
        while (!play->points.empty() && play->points.back().tick >= point.tick)
            play->points.pop_back();
        if (!play->points.empty())
            if (auto hold = HoldStill(play->points.back(), point))
                play->points.push_back(std::move(*hold));
        play->points.push_back(std::move(point));
        if (play->points.size() > 64)
            play->points.pop_front();
    }
    else if (const auto* refused = MessageAs<NotifyBodyRefused>(aNotice))
    {
        auto& watch = m_bodies[*refused].watch;
        watch = AfterRefusal(watch, aNow);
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
                m_bodies[id].watch = {BodyStage::Refused};
        }
    }
    else if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        const BodyId id{retired->actor, retired->life};
        m_landed.erase(id);
        Forget(id);
    }
    else if (const auto* item = MessageAs<NotifyLooseItem>(aNotice))
        OnItem(*item, aNow);
    else if (const auto* taken = MessageAs<NotifyTaken>(aNotice))
        OnItem({taken->object}, aNow);
    else if (const auto* setting = MessageAs<NotifyBodySetting>(aNotice))
    {
        if (!setting->motion)
            m_settings.erase(setting->object);
        else if (ValidSetting(*setting))
        {
            if (setting->motion == 4)
                Forget({setting->object});
            auto& known = m_settings[setting->object];
            known = {*setting, SameCommand(known.value, *setting) ? known.model : 0};
            m_newSetting = true;
        }
    }
}

bool Bodies::Owner(const CopyView& aActors, const BodyRoot& aMotion, const BodySample& aSample) const
{
    const auto* row = Find(aActors.actors, aSample.id.subject);
    const ActorLife life{aSample.id.subject, aSample.id.life};
    if (!row || row->record.actor.body != life)
        return false;
    const bool dead = row->record.actor.state.dead || aMotion.toldDeath(life);
    if (dead != (aSample.phase == BodyPhase::Dead))
        return false;
    if (dead)
        if (const auto* root = aMotion.motion(life.actor); root && root->latest.body == life)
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

void Bodies::Record(LocalBody& aBody, const BodyPoint& aSample, ActorLife aPlayer)
{
    if (!aBody.play)
        return;
    auto& track = aBody.play->track;
    if (aSample.phase != track.latest.phase || aSample.parts.size() != track.latest.parts.size())
        return;
    if (!SamePose(aBody.anchor, aSample))
        aBody.anchor = aSample;
    if (track.dragger == ActorLife{} && (aSample.phase == BodyPhase::Down || aSample.phase == BodyPhase::Dead) &&
        QuietBody(aBody.anchor, aSample))
    {
        m_session.Send(MessageFrom<RequestBodyEdit>({BodyChange::Rest, aPlayer, aSample}));
        aBody.watch = {BodyStage::AwaitingReply};
    }
    else if (SendBody(track.latest, aSample))
    {
        m_session.SendPose(MessageFrom<RequestBodySample>(aSample));
        track.latest = aSample;
    }
}

void Bodies::RestPiles(const BodyScene& aScene, const CopyView& aActors, uint64_t aNow)
{
    std::map<BodyId, PileMember> members;
    for (const auto& [id, read] : aScene.reads)
    {
        if (id.life != LifeId{} || read.held)
            continue;
        auto* body = Find(m_bodies, id);
        if (!body || !body->play || body->watch.stage != BodyStage::Watching)
            continue;
        auto& play = *body->play;
        if (play.track.resting || play.track.writer != aActors.here || !SamePose(body->anchor, read.sample))
            continue;
        if (read.touched)
            play.touched = aNow;
        members.emplace(id, PileMember{body->anchor.tick, play.touched, read.contacts});
    }
    for (const auto id : ReadyPiles(members, aNow))
    {
        auto sample = aScene.reads.at(id).sample;
        auto& body = m_bodies.at(id);
        if (!body.play)
            continue;
        sample.action = body.play->track.latest.action;
        sample.tick = aNow;
        m_session.Send(MessageFrom<RequestBodyEdit>({BodyChange::Rest, aActors.local, sample}));
        body.watch = {BodyStage::AwaitingReply};
    }
}

BodyContact Bodies::Source(const BodyScene& aScene, const BodyRead& aRead, BodyWatch aWatch) const
{
    // The solver can move a plate before the bucket's grant comes back.
    // Remember the source even if it has already bounced away by then.
    const auto here = m_session.Local();
    BodyContact result{aWatch.source};
    for (const auto other : aRead.contacts)
    {
        const auto* seen = Find(aScene.reads, other);
        const auto* body = Find(m_bodies, other);
        const auto grip = Moving(other);
        const bool ours = grip && grip->writer == here;
        if (ours && (!m_items.contains(other.subject) || (seen && seen->held)))
            return {other, grip->action};
        const bool released = body && (body->watch.stage == BodyStage::ReleasedHere ||
                                       body->watch.stage == BodyStage::ClaimingThrow);
        if (result.source == BodyId{} && (ours || released || (seen && seen->touched)))
            result.source = other;
    }
    if (aWatch.stage == BodyStage::AwaitingSource && !m_items.contains(aWatch.source.subject))
        if (const auto grip = Moving(aWatch.source); grip && grip->writer == here)
            result.action = grip->action;
    return result;
}

// Another game's hold plays on its writer's clock, a release's last steps included.
bool Bodies::FollowHold(const LooseItem& aItem, PlayerId aHere, const BodyRead& aRead, const Pose* apShown,
                        BodyCommand& aCommand)
{
    const auto id = aRead.sample.id;
    const bool here = aItem.grip && aItem.grip->writer == aHere;
    const auto* played = Find(m_bodies, id);
    if (!PlaysHold(aItem.grip.has_value(), here, apShown, played && played->play))
        return false;
    Forget(id);
    aCommand.group = here ? BodyGroup::Moving : BodyGroup::Played;
    aCommand.supported = !here;
    if (!here && apShown)
        SupportHold(aCommand, aRead, *apShown);
    return true;
}

void Bodies::Read(const CopyView& aActors, const BodyRoot& aMotion, const BodyRead& aRead, const BodyScene& aScene,
                  uint64_t aNow, const LooseItem* apItem, const Pose* apShown, ActionId aLast,
                  BodyCommand& aCommand)
{
    BodyPoint sample{aRead.sample};
    const auto id = sample.id;
    const bool loose = id.life == LifeId{};
    if (!ValidBody(sample) || (apItem && !apItem->present))
        return;
    if (apItem && FollowHold(*apItem, aActors.here, aRead, apShown, aCommand))
        return;
    aCommand.followNode = aRead.nodeBehind && !aRead.held;
    auto& body = m_bodies[id];
    const auto* track = Current(id);
    const bool idle = loose && (!track || track->resting);
    if (idle)
        sample.action = std::max(m_lastRest, apItem ? apItem->pose.action : ActionId{});
    else
        sample.action = track ? track->latest.action : aLast;
    sample.tick = aNow;
    const bool fresh = body.anchor.id != id;
    if (fresh)
        body.anchor = sample;
    BodyFrameFacts frame{.here = aActors.here,
                         .host = aActors.host == aActors.here,
                         .owner = !loose && Owner(aActors, aMotion, sample),
                         .now = aNow,
                         .contact = idle ? Source(aScene, aRead, body.watch) : BodyContact{},
                         .fresh = fresh};
    if (body.play)
    {
        auto& play = *body.play;
        if (track)
            play.reached = ReachedRead(play.reached, aRead, *track);
        frame.model = play.model;
        frame.repairs = play.repairs;
        frame.reached = aRead.model != 0 && play.reached == aRead.model;
    }
    const auto plan = PlanBody(body.watch, aRead, body.anchor, track, frame);
    // A wake recovered on the rest it was put exactly on stays in that rest's window and count (KeepRest).
    if (body.play && !body.play->final && body.watch.stage == BodyStage::Settled && plan.next.stage == BodyStage::Placed)
        body.play->started = aNow;
    body.watch = plan.next;
    switch (plan.task)
    {
    case BodyTask::Wait:
        return;
    case BodyTask::Forget:
        return Forget(id);
    case BodyTask::Release:
        aCommand.release = !loose;
        return;
    case BodyTask::Ask:
        return m_session.Send(MessageFrom<RequestBodyRest>(id));
    case BodyTask::Edit: {
        if (plan.change == BodyChange::Place)
            body.anchor = sample;
        BodyEdit edit{plan.change, aActors.local, sample};
        if (edit.change == BodyChange::Spread)
        {
            edit.source = frame.contact.source;
            edit.sourceAction = frame.contact.action;
        }
        return m_session.Send(MessageFrom<RequestBodyEdit>(edit));
    }
    case BodyTask::SendAxis:
        m_session.Send(MessageFrom<RequestBodyEdit>({BodyChange::Place, aActors.local, body.anchor}));
        if (!PendingAxis(body.watch.stage))
            return;
        [[fallthrough]];
    case BodyTask::KeepAxis:
        body.anchor = std::move(sample);
        return;
    case BodyTask::Record:
        aCommand.group = BodyGroup::Moving;
        return Record(body, sample, aActors.local);
    case BodyTask::Repair:
        if (body.play)
            ++body.play->repairs;
        return Present(body, aRead, aCommand, aNow, true);
    case BodyTask::Present:
        return Present(body, aRead, aCommand, aNow);
    case BodyTask::Hold:
        if (body.play)
            aCommand.knock = ReplayKnock(sample.phase, BodyPhase::Down, body.play->knocked);
        return;
    }
}

// A loose body's exact place opens its window, and so does each creep undone. A shove undone counts (KeepRest).
void Bodies::PlacedAsleep(Playback& aPlay, const BodySample& aSeen, const BodySample& aGoal, uint64_t aNow,
                          bool aRepair)
{
    if (!aPlay.final && SingleBody(aSeen))
    {
        aPlay.final = true;
        aPlay.started = aNow;
        aPlay.corrections = 0;
    }
    else if (aPlay.final && !aRepair && CreepsOff(aSeen, aGoal))
        aPlay.started = aNow;
    else if (aPlay.final)
        ++aPlay.corrections;
}

// The bodies' places or velocities for this write.
void Bodies::Drive(Playback& aPlay, const BodyRead& aRead, const BodySample& aGoal, bool aFirst, uint64_t aNow,
                   BodyCommand& aCommand) const
{
    if (aCommand.write == BodyWrite::Steer)
    {
        const auto last = std::min(aNow, m_previous);
        const float frame = static_cast<float>(aNow - last) / 1000.f;
        const bool moving = !aPlay.track.resting;
        // From the last frame: it lay still until then.
        if (aFirst && moving && aGoal.id.life != LifeId{})
            aPlay.start = FlightStart{aRead.sample, aGoal, last};
        aCommand.parts =
            SteerGroup(aRead.sample, aPlay.start && moving ? TakeUp(*aPlay.start, aGoal, aNow) : aGoal, frame);
    }
    else if (aCommand.write == BodyWrite::Place || aCommand.write == BodyWrite::PlaceAsleep)
    {
        // Skyrim moves a flying ragdoll's root along itself. Moved by us, it throws every body (physics.md).
        const bool flies = aCommand.write == BodyWrite::Place && aGoal.phase == BodyPhase::Dead;
        aCommand.root = flies ? aRead.sample.root : aGoal.root;
        aCommand.parts = aGoal.parts;
    }
}

void Bodies::Present(LocalBody& aBody, const BodyRead& aRead, BodyCommand& aCommand, uint64_t aNow, bool aRepair)
{
    if (!aBody.play)
        return;
    auto& play = *aBody.play;
    const auto& track = play.track;
    auto& points = play.points;
    while (points.size() >= 2 && points[1].tick <= m_clock.Tick())
        points.pop_front();
    // A copy at rest waits for the push's first point, which is still its first when that comes.
    if (track.latest.id.life == LifeId{} &&
        AwaitFirstPoint(aRead.sample, track.resting, points.front().tick, m_clock.Tick()))
        return;
    const bool first = !play.model || aRead.model != play.model;
    if (first)
    {
        play.started = aNow;
        play.model = aRead.model;
        play.final = false;
        play.corrections = 0;
        play.start.reset();
        aBody.watch = {};
        // Standing replaces the first bone's identity with the scene node.
        // A late viewer may start a get-up once, even across this change.
        if (track.latest.phase != BodyPhase::Rising)
            play.knocked = false;
    }
    const auto phase = aRead.sample.phase;
    aCommand.knock = ReplayKnock(phase, track.latest.phase, play.knocked);
    if (aCommand.knock == KnockStep::Knock || phase == BodyPhase::Down || phase == BodyPhase::Rising)
        play.knocked = true;
    if (track.latest.phase == BodyPhase::Standing)
    {
        if (phase == BodyPhase::Standing)
            aBody.watch = {BodyStage::Settled};
        return;
    }
    if (phase == BodyPhase::Standing || (phase == BodyPhase::Dead) != (track.latest.phase == BodyPhase::Dead))
        return;
    const auto goal = points.size() == 1 ? points.front() : BodyAt(points[0], points[1], m_clock.Tick());
    if (!Adjoins(aRead.sample.root, goal.root, Indoors(m_cells, aRead.sample.root.cell, goal.root.cell)) ||
        aRead.sample.parts.size() != goal.parts.size())
        return;
    const auto elapsed = aNow - std::min(aNow, play.started);
    const auto stage = aBody.watch.stage;
    const bool placed = stage == BodyStage::Placed || stage == BodyStage::Confirmed;
    if (!track.resting)
        aCommand.write = FollowMotion(aRead, goal, first);
    else if (play.final || (aRepair && SingleBody(aRead.sample)))
        aCommand.write = KeepRest(aRead, goal, aRepair, play.corrections, elapsed);
    else
        aCommand.write = FollowRest(aRead, goal, placed, elapsed);
    if (aCommand.write == BodyWrite::Place || aCommand.write == BodyWrite::PlaceAsleep)
        play.reached = aRead.model;
    if (track.resting)
    {
        aBody.watch = {AfterWrite(stage, aCommand.write)};
        if (aBody.watch.stage == BodyStage::Settled)
            aBody.anchor = aRead.sample;
        if (aCommand.write == BodyWrite::PlaceAsleep)
            PlacedAsleep(play, aRead.sample, goal, aNow, aRepair);
    }
    else
        aCommand.group = BodyGroup::Played;
    Drive(play, aRead, goal, first, aNow, aCommand);
}

// SetMotionType is a script command, not an update to repeat on the same 3D.
void Bodies::ApplySettings()
{
    m_newSetting = false;
    for (auto& [id, setting] : m_settings)
    {
        const auto model = m_pPort->ModelOf(id);
        if (!model || (model != setting.model && m_pPort->SetMotion(setting.value)))
            setting.model = model;
        if (model && setting.model == model && setting.value.place &&
            PlaceHere(setting.value, m_pPort->KeyframedPlace(id)))
            m_pPort->PlaceKeyframed(id, {*setting.value.place, setting.value.parts});
    }
}

BodyScene Bodies::ReadScene(const CopyView& aActors, std::span<const ActorSource> aSources,
                            const std::map<SubjectId, Pose>& aShown, bool aPoll)
{
    std::vector<BodyId> ids, sleeping;
    for (const auto& [id, body] : m_bodies)
    {
        const auto stage = body.watch.stage;
        if (aPoll || (stage != BodyStage::Settled && stage != BodyStage::Missing))
            ids.push_back(id);
        else if (body.play && body.play->track.latest.phase == BodyPhase::Dead)
            sleeping.push_back(id);
    }
    for (const auto& [id, grip] : m_items)
        if (grip.writer != PlayerId{})
            ids.push_back({id});
    // A copy still plays a released hold's last steps (Inventory::PlayHeld).
    for (const auto& [id, pose] : aShown)
        if (!m_items.contains(id))
            ids.push_back({id});
    return m_pPort->Read(aActors, aSources, ids, sleeping);
}

// The host tells each step like a script's SetMotionType.
void Bodies::MoveStranded(BodyScene& aScene, bool aHosting)
{
    for (const auto& [id, item] : aScene.stranded)
    {
        const auto* told = aHosting ? nullptr : Find(m_settings, id);
        const auto step = NextStep(item, told && told->value.motion == 4);
        const BodySetting setting{id, step == StrandedStep::Free ? item.motion : 4, step == StrandedStep::Free};
        if (step == StrandedStep::Return ? m_pPort->PlaceKeyframed(id, {item.stood, {}})
                                         : step == StrandedStep::Free && m_pPort->SetMotion(setting))
            aScene.settings.push_back({setting, m_pPort->ModelOf(id)});
    }
}

// Forgets what no longer plays: a body that stood up, or one at rest that is gone or moves again.
void Bodies::DropPlayed(const BodyScene& aScene, HostBodies* apHost, uint64_t aNow, bool aPoll)
{
    for (auto it = m_bodies.begin(); it != m_bodies.end();)
    {
        auto& [id, body] = *it++;
        const auto* seen = Find(aScene.reads, id);
        if (!body.play)
        {
            if (aPoll && !seen)
                Forget(id);
            continue;
        }
        const auto& track = body.play->track;
        if (body.watch.stage != BodyStage::Settled)
        {
            if (aPoll && !seen && track.resting)
            {
                body.watch = {BodyStage::Missing};
                body.play->reached = 0;
            }
            continue;
        }
        if (track.latest.phase == BodyPhase::Standing)
            Forget(id);
        else if (aPoll && (apHost ? apHost->DropRest(track, seen) : !seen && id.life == LifeId{}))
        {
            if (seen && seen->awake && id.life == LifeId{})
            {
                // No new activation is guaranteed while an island is awake.
                body.anchor = track.latest;
                body.anchor.tick = aNow;
                body.play.reset();
                body.watch = {};
                m_clock.Retire(id.subject);
            }
            else
                Forget(id);
        }
    }
}

void Bodies::BetweenFrames(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                           const BodyRoot& aMotion, const std::map<SubjectId, LooseItem>& aItems,
                           const std::map<SubjectId, Pose>& aShown, HostBodies* apHost, uint64_t aNow)
{
    if (!m_pPort)
        return;
    if (!m_session.AcceptingInput())
        return m_pPort->Present({});
    const bool poll = aNow >= m_poll;
    if (!apHost && (poll || m_newSetting))
        ApplySettings();
    auto scene = ReadScene(aActors, aSources, aShown, poll);
    if (!scene.observed)
        return m_pPort->Present({});
    if (poll)
        m_poll = aNow + 1000;
    MoveStranded(scene, apHost != nullptr);
    if (apHost && (poll || !scene.settings.empty()))
        apHost->Settings(scene.settings, aNow);
    if (apHost && poll)
        apHost->AnswerLate(aNow);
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
        const auto* item = id.life == LifeId{} ? Find(aItems, id.subject) : nullptr;
        const auto* shown = item ? Find(aShown, id.subject) : nullptr;
        const auto last = apHost && id.life != LifeId{} ? apHost->LastRest(id) : ActionId{};
        Read(aActors, aMotion, read, scene, aNow, item, shown, last, command);
        if (command.group != BodyGroup::Original || command.knock != KnockStep::None || command.release ||
            command.followNode || command.write != BodyWrite::None)
            commands.push_back(std::move(command));
    }
    RestPiles(scene, aActors, aNow);
    DropPlayed(scene, apHost, aNow, poll);
    m_pPort->Present(commands);
    m_previous = aNow;
}

void Bodies::Shutdown(bool aReplaced)
{
    if (m_pPort)
        m_pPort->Clear(aReplaced);
}
} // namespace Coop
