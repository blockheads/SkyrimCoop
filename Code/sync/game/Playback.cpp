#include <Messages/ArrivalMessages.h>
#include <Messages/CharacterSheetMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <Messages/RideMessages.h>
#include <game/Game.h>

namespace Coop
{
ActorFacts Game::Host::Facts(SubjectId aId) const
{
    if (const auto* role = actors.Role(aId))
        return {role->body, role->owner, role->player, role->alive, activities.Use(role->body)};
    return {};
}

void Game::Host::Drive(const std::optional<DriveChange>& aChange)
{
    if (!aChange)
        return;
    if (aChange->begin)
        motion.StartDriving(actors.Role(aChange->horse.actor), actors.Role(aChange->driver.actor));
    else
        motion.StopDriving(aChange->driver, aChange->last);
}

void Game::Host::Retire(ActorLife aBody)
{
    StopPair(aBody);
    Drive(mounts.Gone(aBody));
    motion.Retire(aBody);
    graphs.Retire(aBody);
}

void Game::Host::OnRequest(PlayerId aSender, const RequestMessage& aRequest, Inventory& aLocal)
{
    if (const auto* reply = MessageAs<RequestEntry>(aRequest))
        return Reply(aSender, *reply);
    if (const auto* update = MessageAs<RequestCharacterSheet>(aRequest))
        return RecordCharacter(aSender, update->id, update->body, update->sheet);
    if (tools.OnRequest(loop, aSender, aRequest) || OnPair(aSender, aRequest))
        return;
    if (const auto* horse = MessageAs<RequestHorseReport>(aRequest))
    {
        if (mounts.Report(aSender, *horse, Facts(horse->horse.actor),
                          horse->npc ? Facts(horse->npc->actor) : ActorFacts{},
                          horse->npc && actors.Retired(*horse->npc)))
            motion.OnEdit(aSender, actors.Role(horse->horse.actor),
                          {MotionChange::Start, {horse->horse, {}, horse->tick, horse->place}});
        return;
    }
    if (const auto* press = MessageAs<RequestRide>(aRequest))
        return mounts.Press(aSender, *press, Facts(press->horse.actor), Facts(press->rider.actor));
    if (const auto* result = MessageAs<RequestBoardingResult>(aRequest))
        return Drive(mounts.Result(aSender, *result, Facts(result->rider.actor)));
    if (const auto* end = MessageAs<RequestRideEnd>(aRequest))
        return Drive(mounts.End(aSender, *end));
    if (const auto* sample = MessageAs<RequestActorSample>(aRequest))
        return motion.OnSample(aSender, actors.Role(sample->body.actor), *sample);
    if (const auto* edit = MessageAs<RequestMotionEdit>(aRequest))
        return motion.OnEdit(aSender, actors.Role(edit->sample.body.actor), *edit);
    if (const auto* change = MessageAs<RequestHandoff>(aRequest))
    {
        if (!mounts.FindHorse(change->body.actor))
            motion.OnHandoff(aSender, actors.Role(change->body.actor), actors.Role(change->driver.actor), *change);
        return;
    }
    if (const auto* point = MessageAs<RequestGraphPoint>(aRequest))
        return graphs.OnPoint(aSender, actors.Role(point->next.stream.body.actor), *point);
    if (const auto* run = MessageAs<RequestGraphRun>(aRequest))
        return graphs.OnRun(aSender, actors.Role(run->first.stream.body.actor), *run);
    if (const auto* end = MessageAs<RequestGraphEnd>(aRequest))
        return graphs.OnEnd(aSender, actors.Role(end->body.actor), *end);
    if (const auto* ask = MessageAs<RequestGraphRefresh>(aRequest))
        return graphs.OnRefresh(aSender, *ask);
    if (const auto* report = MessageAs<RequestActorReport>(aRequest))
    {
        const auto actor = Facts(report->body.actor);
        if (report->state.dead && actor.body == report->body && pairs.Confirm(aSender, actor))
            return;
    }
    if (const auto retired = actors.OnRequest(aSender, aRequest))
        Retire(*retired);
    if (const auto* report = MessageAs<RequestActorReport>(aRequest))
    {
        const auto* role = actors.Role(report->body.actor);
        if (role && role->player && role->owner == aSender)
            if (const auto* record = actors.Record(report->body.actor); record && record->actor == *report)
                tools.Observe(loop, *record);
        if (report->state.dead && role && role->body == report->body && !role->alive)
        {
            StopPair(role->body);
            Drive(mounts.Gone(role->body));
        }
    }
    inventory.OnRequest(loop, aSender, aRequest, aLocal);
}
} // namespace Coop
