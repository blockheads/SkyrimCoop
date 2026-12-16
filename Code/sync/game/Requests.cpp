#include <Messages/CharacterSheetMessages.h>
#include <Messages/ConversationMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/DeathMessages.h>
#include <Messages/FightMessages.h>
#include <Messages/FollowerMessages.h>
#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/JusticeMessages.h>
#include <Messages/MapMessages.h>
#include <Messages/ObjectMessages.h>
#include <Messages/PlaybackMessages.h>
#include <Messages/RideMessages.h>
#include <Messages/SceneMessages.h>
#include <Messages/ScriptMessages.h>
#include <Messages/SorceryMessages.h>
#include <Messages/StealthMessages.h>
#include <Messages/TimeMessages.h>
#include <Messages/TravelMessages.h>
#include <game/Game.h>
#include <join/rules/Seats.h>
#include <party/rules/Actors.h>

namespace Coop
{
std::vector<RestActor> Game::Host::RestActors(bool aNeeded) const
{
    std::vector<RestActor> party;
    if (!aNeeded)
        return party;
    party.reserve(inventory.JoinOrder().size());
    for (const auto player : inventory.JoinOrder())
    {
        const auto& actor = inventory.Player(player);
        party.push_back({player, actor.body, actor.alive, Fighting(actor)});
    }
    return party;
}

void Game::Host::ReportRest(RestRefusal aResult)
{
    if (!aResult.reason.empty())
        tools.Refuse(loop, aResult.starter, aResult.reason);
}

void Game::Host::OnRequest(PlayerId aSender, const RequestMessage& aRequest, Inventory& aLocal, uint64_t aNow)
{
    if (const auto* practice = MessageAs<RequestSkillPractice>(aRequest))
        return RecordPractice(aSender, practice->id, practice->body, practice->skills);
    if (const auto* fields = MessageAs<RequestScriptFields>(aRequest))
        return RecordFields(aSender, *fields, aNow);
    if (const auto* update = MessageAs<RequestCharacterSheet>(aRequest))
        return RecordCharacter(aSender, update->id, update->body, update->sheet, update->through);
    if (const auto* deed = MessageAs<StoryEventRequest>(aRequest))
        return quests.Request(loop, aSender, Facts(deed->player.actor), *deed, aNow);
    if (const auto* press = MessageAs<RequestFollowerPress>(aRequest))
        return followers.Press({aSender, *press}, Facts(press->player.actor), Facts(press->target.actor));
    if (const auto* answer = MessageAs<RequestScreenAnswer>(aRequest))
        return scenes.Answer(loop, aSender, *answer);
    if (const auto* vote = MessageAs<RequestDialogueVote>(aRequest))
        return dialogue.Request(loop, aSender, *vote);
    if (const auto* fall = MessageAs<RequestPlayerFall>(aRequest))
        return Fall(aSender, *fall);
    if (const auto* edit = MessageAs<RequestMapChange>(aRequest))
        return maps.Request(loop, aSender, Facts(edit->player.actor), *edit);
    if (const auto* trip = MessageAs<PartyTravelRequest>(aRequest))
        return OnTravel(aSender, *trip, aNow);
    if (const auto* wait = MessageAs<WaitRequest>(aRequest))
        return ReportRest(time.RequestRest(loop, aSender, *wait, RestActors(wait->action == RestAction::Start)));
    if (const auto* clock = MessageAs<TimeScaleRequest>(aRequest))
    {
        if (const auto* player = inventory.FindPlayer(aSender))
            time.ReportClock(loop, aSender, player->body, clock->rate, clock->combat);
        return;
    }
    if (const auto* region = MessageAs<WeatherRegionRequest>(aRequest))
        return time.ReportRegion(loop, aSender, region->region);
    if (const auto* set = MessageAs<SetTimeCommandRequest>(aRequest))
    {
        const auto command = time.Command(loop, aSender, set->minutes, set->weather);
        if (!command.empty())
            tools.Command(loop, aSender, command);
        return;
    }
    if (const auto* use = MessageAs<RequestObjectUse>(aRequest))
        return objects.Request(loop, aSender, Facts(use->player.actor), *use);
    if (const auto* move = MessageAs<RequestNpcMove>(aRequest))
        return objects.MoveNpc(loop, aSender, Facts(move->player.actor), Facts(move->actor.actor), *move);
    if (const auto* command = MessageAs<RequestWorldCommand>(aRequest))
        return objects.Command(loop, aSender, Facts(command->player.actor), *command);
    if (const auto* points = MessageAs<RequestBeastPoints>(aRequest))
        return objects.BeastPoints(loop, aSender, Facts(points->player.actor), *points);
    if (const auto* touch = MessageAs<RequestTrapTouch>(aRequest))
    {
        const auto actor = ContactActor(Facts(touch->target.actor), GraphRole(touch->target));
        return objects.Contact(loop, aSender, actor, *touch);
    }
    if (const auto* tap = MessageAs<RequestTake>(aRequest))
        return OnTake(aSender, *tap, aLocal);
    const auto* alarm = MessageAs<RequestOffence>(aRequest);
    const auto* holder = MessageAs<RequestHolder>(aRequest);
    if (alarm || holder)
    {
        const auto route = SelectSeatRequest(visits.Playing(aSender), alarm != nullptr, holder != nullptr);
        if (route == SeatRequest::Offence)
            crime.Request(loop, aSender, *alarm, Facts(alarm->player.actor), Facts(alarm->victim.actor));
        else if (route == SeatRequest::Holder)
            holders.Request(loop, aSender, *holder);
        return;
    }
    // Physics can consume root movement while it owns the body.
    if (tools.OnRequest(loop, aSender, aRequest, aNow) || physics.OnRequest(aSender, aRequest, aNow) ||
        OnPair(aSender, aRequest))
        return;
    if (const auto* weather = MessageAs<RequestSpellWeather>(aRequest))
        return time.CastWeather(loop, aSender, *weather, Facts(weather->caster.actor));
    if (const auto* exposure = MessageAs<RequestExposure>(aRequest))
        return stealth.ExposureOf(aSender, exposure->player, Facts(exposure->player.body.actor), exposure->tick);
    if (const auto* cast = MessageAs<RequestHandCast>(aRequest))
        return magic.Cast(aSender, *cast, Facts(cast->caster.actor), Facts(cast->target.actor));
    if (const auto* shot = MessageAs<RequestSpellFlight>(aRequest))
        return magic.Launch(aSender, *shot, Facts(shot->shooter.actor));
    if (const auto* effect = MessageAs<RequestSpellLanding>(aRequest))
        return magic.Land(aSender, *effect, Facts(effect->caster.actor), Facts(effect->target.actor),
                          mounts.RideFor(effect->caster), mounts.RideFor(effect->target), aNow);
    if (const auto* use = MessageAs<RequestHealUse>(aRequest))
        return magic.Heal(aSender, *use, Facts(use->caster.actor), Facts(use->target.actor), aNow);
    if (const auto* state = MessageAs<RequestAuraState>(aRequest))
        return magic.Effects(aSender, *state, Facts(state->body.actor), Facts(state->commander.actor));
    if (const auto* flash = MessageAs<RequestEffectBurst>(aRequest))
        return magic.Flash(aSender, *flash, Facts(flash->body.actor));
    if (const auto* hit = MessageAs<RequestStrike>(aRequest))
        return combat.Hit(aSender, *hit, Facts(hit->attacker.actor), Facts(hit->victim.actor),
                          mounts.RideFor(hit->attacker), mounts.RideFor(hit->victim));
    if (const auto* fight = MessageAs<RequestFight>(aRequest))
        return ReportFight(aSender, *fight);
    if (const auto* horse = MessageAs<RequestHorseReport>(aRequest))
        return ReportHorse(aSender, *horse);
    if (const auto* press = MessageAs<RequestRide>(aRequest))
        return mounts.Press(aSender, *press, Facts(press->horse.actor), Facts(press->rider.actor));
    if (const auto* result = MessageAs<RequestBoardingResult>(aRequest))
        return Drive(mounts.Result(aSender, *result, Facts(result->rider.actor)));
    if (const auto* end = MessageAs<RequestRideEnd>(aRequest))
        return Drive(mounts.End(aSender, *end));
    if (const auto* sample = MessageAs<RequestActorSample>(aRequest))
    {
        if (motion.OnSample(aSender, actors.Role(sample->body.actor), *sample) && sample->light)
            stealth.Light(aSender, sample->body, Facts(sample->body.actor), sample->tick, *sample->light);
        return;
    }
    if (const auto* edit = MessageAs<RequestMotionEdit>(aRequest))
        return motion.OnEdit(aSender, actors.Role(edit->sample.body.actor), *edit);
    if (const auto* point = MessageAs<RequestGraphPoint>(aRequest))
        return graphs.OnPoint(aSender, GraphRole(point->next.stream.body), *point);
    if (const auto* run = MessageAs<RequestGraphRun>(aRequest))
        return graphs.OnRun(aSender, GraphRole(run->first.stream.body), *run);
    if (const auto* end = MessageAs<RequestGraphEnd>(aRequest))
        return graphs.OnEnd(aSender, GraphRole(end->body), *end);
    if (const auto* ask = MessageAs<RequestGraphRefresh>(aRequest))
        return graphs.OnRefresh(aSender, *ask);
    // A paired death can finish the request before the actor record changes.
    const auto* report = MessageAs<RequestActorReport>(aRequest);
    if (report && report->state.dead)
    {
        const auto actor = Facts(report->body.actor);
        if (actor.body == report->body && pairs.Confirm(aSender, actor))
            return;
    }
    if (const auto retired = actors.OnRequest(aSender, aRequest))
        Retire(*retired);
    if (report)
        AfterActorReport(aSender, *report);
    inventory.OnRequest(loop, aSender, aRequest, aLocal, physics.Dragging(aSender), aNow);
}
} // namespace Coop
