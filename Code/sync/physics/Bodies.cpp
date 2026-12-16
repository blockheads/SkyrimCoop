#include <Messages/BodyMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <physics/Bodies.h>
#include <physics/HostBodies.h>
#include <physics/rules/HostFlight.h>
#include <physics/rules/LocalFlight.h>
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
    const auto* prior = Find(m_items, id.subject);
    const auto step = DecideItem(aItem, prior);
    switch (step)
    {
    case ItemStep::Remove:
    case ItemStep::Hold:
        Forget(id);
        break;
    case ItemStep::Release:
        m_bodies[id].watch = WatchRelease(*prior, m_session.Local(), aNow);
        break;
    case ItemStep::Leave:
        break;
    }
    if (step == ItemStep::Hold && aItem.grip)
        m_items[id.subject] = *aItem.grip;
    else
        m_items.erase(id.subject);
}

void Bodies::Track(const BodyTrack& aTrack, uint64_t aNow)
{
    const auto id = aTrack.latest.id;
    if (!AcceptsTrack(Current(id), aTrack, m_items.contains(id.subject)))
        return;
    m_lastRest = LatestRest(m_lastRest, aTrack);
    auto& body = m_bodies[id];
    const auto* previous = Current(id);
    const bool alreadyDown = StaysKnocked(body.play && body.play->knocked, aTrack);
    const bool dropped = LosesDrag(previous, aTrack.dragger, m_session.Local());
    if (previous && id.life == LifeId{})
        m_clock.Retire(id.subject);
    m_landed.erase(id);
    body.watch = AfterGrant(body.watch, body.anchor.tick, aTrack, dropped, m_session.Local());
    if (!KeepsAnchor(body.watch.stage))
        body.anchor = aTrack.latest;
    auto& play = body.play.emplace(Playback{.track = aTrack, .knocked = alreadyDown});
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
        auto& watch = m_bodies[*refused].watch;
        watch = AfterRefusal(watch, aNow);
    }
    else if (const auto* state = MessageAs<NotifyMotionState>(aNotice))
    {
        const BodyId id{state->latest.body.actor, state->latest.body.life};
        const auto takeover = DecideTakeover(Current(id), *state, m_session.Local());
        if (takeover.landed)
            m_landed.insert(id);
        if (takeover.replaced)
            Forget(id);
        if (takeover.refused)
            m_bodies[id].watch = {BodyStage::Refused};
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
            if (ScriptHolds(*setting))
                Forget({setting->object});
            m_settings[setting->object] = {*setting};
            m_newSetting = true;
        }
    }
}

bool Bodies::Owner(const CopyView& aActors, const BodyRoot& aMotion, const BodySample& aSample) const
{
    return OwnsBody(aActors, aMotion(aSample.id.subject), aSample);
}

std::optional<Grip> Bodies::Moving(BodyId aId) const
{
    return MovingGrip(aId, Find(m_items, aId.subject), Current(aId));
}

void Bodies::Record(LocalBody& aBody, const BodyPoint& aSample, ActorLife aPlayer)
{
    if (!aBody.play)
        return;
    auto& track = aBody.play->track;
    const auto plan = DecideRecord(track, aBody.anchor, aSample);
    if (plan.anchor)
        aBody.anchor = aSample;
    switch (plan.work)
    {
    case RecordWork::Ignore:
    case RecordWork::Keep:
        break;
    case RecordWork::Rest:
        m_session.Send(MessageFrom<RequestBodyEdit>({BodyChange::Rest, aPlayer, aSample}));
        aBody.watch = {BodyStage::AwaitingReply};
        break;
    case RecordWork::Send:
        m_session.SendPose(MessageFrom<RequestBodySample>(aSample));
        track.latest = aSample;
        break;
    }
}

void Bodies::RestPiles(const BodyScene& aScene, const CopyView& aActors, uint64_t aNow)
{
    std::map<BodyId, PileMember> members;
    for (const auto& [id, read] : aScene.reads)
    {
        auto* body = Find(m_bodies, id);
        if (!body || !body->play || !JoinsPile(read, body->watch.stage, Current(id), body->anchor, aActors.here))
            continue;
        auto& play = *body->play;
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
    const auto look = [&](BodyId aId) {
        const auto* seen = Find(aScene.reads, aId);
        const auto* body = Find(m_bodies, aId);
        return ContactSeen{aId,
                           Moving(aId),
                           m_items.contains(aId.subject),
                           seen && seen->held,
                           seen && seen->touched,
                           body ? body->watch.stage : BodyStage{}};
    };
    std::vector<ContactSeen> contacts;
    contacts.reserve(aRead.contacts.size());
    for (const auto other : aRead.contacts)
        contacts.push_back(look(other));
    return AttributeContact(aWatch, look(aWatch.source), contacts, m_session.Local());
}

void Bodies::Read(const CopyView& aActors, const BodyRoot& aMotion, const BodyRead& aRead, const BodyScene& aScene,
                  uint64_t aNow, const LooseItem* apItem, ActionId aLast, BodyCommand& aCommand)
{
    BodyPoint sample{aRead.sample};
    const auto id = sample.id;
    const bool loose = id.life == LifeId{};
    switch (DecideItemUse(sample, apItem))
    {
    case ItemUse::Ignore:
        return;
    case ItemUse::Held:
        if (!apItem)
            return;
        return PresentHold(aCommand, aRead, *apItem, aActors.here);
    case ItemUse::Free:
        break;
    }
    aCommand.followNode = FollowsNode(aRead);
    auto& body = m_bodies[id];
    const auto* track = Current(id);
    sample.action = CitedAction(id, track, apItem, m_lastRest, aLast);
    sample.tick = aNow;
    if (body.anchor.id != id)
        body.anchor = sample;
    const BodyFrameFacts frame{aActors.here, aActors.host == aActors.here, !loose && Owner(aActors, aMotion, sample),
                               aNow, body.play ? body.play->model : 0,
                               NeedsSource(id, track) ? Source(aScene, aRead, body.watch) : BodyContact{}};
    const auto plan = PlanBody(body.watch, aRead, body.anchor, track, frame);
    if (body.play && body.watch.stage == BodyStage::Settled && plan.next.stage == BodyStage::Placed)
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
    case BodyTask::Present:
        return Present(body, aRead, aCommand, aNow);
    case BodyTask::Hold:
        if (body.play)
            aCommand.knock = ReplayKnock(sample.phase, BodyPhase::Down, body.play->knocked);
        return;
    }
}

void Bodies::Present(LocalBody& aBody, const BodyRead& aRead, BodyCommand& aCommand, uint64_t aNow)
{
    if (!aBody.play)
        return;
    auto& play = *aBody.play;
    const auto& track = play.track;
    const bool first = !play.model || aRead.model != play.model;
    if (first)
    {
        play.started = aNow;
        play.model = aRead.model;
        aBody.watch = {};
    }
    if (ForgetsKnock(track, first))
        play.knocked = false;
    const auto phase = aRead.sample.phase;
    aCommand.knock = ReplayKnock(phase, track.latest.phase, play.knocked);
    if (RemembersKnock(aCommand.knock, phase))
        play.knocked = true;
    switch (DecideBodyReplay(phase, track.latest.phase))
    {
    case ReplayUse::Wait:
        return;
    case ReplayUse::Settle:
        aBody.watch = {BodyStage::Settled};
        return;
    case ReplayUse::Play:
        break;
    }
    auto& points = play.points;
    while (points.size() >= 2 && points[1].tick <= m_clock.Tick())
        points.pop_front();
    const auto goal = points.size() == 1 ? points.front() : BodyAt(points[0], points[1], m_clock.Tick());
    if (aRead.sample.root.cell != goal.root.cell || aRead.sample.parts.size() != goal.parts.size())
        return;
    const auto elapsed = aNow - std::min(aNow, play.started);
    const auto stage = aBody.watch.stage;
    aCommand.write = FollowGroup(aRead, goal, first, track.resting, IsPlaced(stage), elapsed);
    const auto after = AfterFollow(track, stage, aCommand.write);
    aCommand.group = after.group;
    if (after.stage)
    {
        aBody.watch = {*after.stage};
        if (aBody.watch.stage == BodyStage::Settled)
            aBody.anchor = aRead.sample;
    }
    if (aCommand.write == BodyWrite::Steer)
    {
        const float frame = static_cast<float>(aNow - std::min(aNow, m_previous)) / 1000.f;
        aCommand.parts = SteerGroup(aRead.sample, goal, frame);
    }
    else if (aCommand.write == BodyWrite::Place || aCommand.write == BodyWrite::PlaceAsleep)
    {
        aCommand.root = goal.root;
        aCommand.parts = goal.parts;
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
    const auto nextPoll = NextBodySweep(aNow, m_poll);
    const bool poll = nextPoll.has_value();
    if (!apHost && (poll || m_newSetting))
    {
        m_newSetting = false;
        for (auto& [id, setting] : m_settings)
        {
            const auto model = m_pPort->ModelOf(id);
            if (!model || (NeedsMotion(model, setting.model) && m_pPort->SetMotion(setting.value)))
                setting.model = model;
        }
    }
    for (const auto& [id, body] : m_bodies)
    {
        switch (DecideWatch(body.watch.stage, Current(id), poll))
        {
        case WatchUse::Skip:
            break;
        case WatchUse::Read:
            ids.push_back(id);
            break;
        case WatchUse::Sleeping:
            sleeping.push_back(id);
            break;
        }
    }
    for (const auto& [id, grip] : m_items)
        if (grip.writer != PlayerId{})
            ids.push_back({id});
    const auto scene = m_pPort->Read(aActors, aSources, ids, sleeping);
    if (!scene.observed)
        return m_pPort->Present({});
    if (nextPoll)
        m_poll = *nextPoll;
    if (apHost && (poll || !scene.settings.empty()))
        apHost->Settings(scene.settings);
    const auto stopped = [&](BodyId aId) {
        const auto* actor = Find(aActors.actors, aId.subject);
        return IsGone(aId, m_landed.contains(aId), aActors.retired.contains({aId.subject, aId.life}),
                      actor ? &actor->record.actor.body : nullptr);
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
        const auto last = apHost && id.life != LifeId{} ? apHost->LastRest(id) : ActionId{};
        Read(aActors, aMotion, read, scene, aNow, item, last, command);
        if (command.group != BodyGroup::Original || command.knock != KnockStep::None || command.release ||
            command.followNode || command.write != BodyWrite::None)
            commands.push_back(std::move(command));
    }
    RestPiles(scene, aActors, aNow);
    for (auto it = m_bodies.begin(); it != m_bodies.end();)
    {
        auto& [id, body] = *it++;
        const auto* seen = Find(scene.reads, id);
        const auto* track = Current(id);
        switch (DecideSweep(body.watch.stage, track, seen != nullptr, poll))
        {
        case SweepStep::Keep:
            break;
        case SweepStep::Forget:
            Forget(id);
            break;
        case SweepStep::Missing:
            body.watch = {BodyStage::Missing};
            break;
        case SweepStep::AskRest:
            if (apHost ? !apHost->DropRest(*track, seen) : !GuestDropsRest(id, seen != nullptr))
                break;
            if (StaysWatched(id, seen))
            {
                body.anchor = track->latest;
                body.play.reset();
                body.watch = {};
                m_clock.Retire(id.subject);
            }
            else
                Forget(id);
            break;
        }
    }
    m_pPort->Present(commands);
    m_previous = aNow;
}

void Bodies::Clear(bool aReplaced)
{
    if (m_pPort)
        m_pPort->Clear(aReplaced);
}
} // namespace Coop
