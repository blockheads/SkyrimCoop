#include <Overloaded.h>
#include <Wire/RequestMessageFactory.h>
#include <game/Game.h>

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

// Every request the host answers, its own player's included, one handler each.
void Game::RouteRequest(Host& aHost, PlayerId aSender, const RequestMessage& aRequest)
{
    const auto facts = [&](ActorLife aBody) { return aHost.Facts(aBody.actor); };
    const auto role = [&](ActorLife aBody) { return aHost.actors.Role(aBody.actor); };
    const auto handlers = Overloaded{
        // Arriving, and the record the host keeps of each player
        [&](const RequestEntry& aReply) {
            // An arriving player owes nothing for an earlier payment.
            m_live->UpdateCrime(aHost);
            aHost.Reply(aSender, aReply);
        },
        [&](const SaveHeldRequest& aOffer) { aHost.visits.Offer(aSender, aOffer); },
        [&](const RequestSkillPractice& aUpdate) {
            aHost.RecordPractice(aSender, aUpdate.id, aUpdate.body, aUpdate.skills);
        },
        [&](const RequestScriptFields& aUpdate) { aHost.RecordFields(aSender, aUpdate, m_now); },
        [&](const RequestCharacterSheet& aUpdate) {
            aHost.RecordCharacter(aSender, aUpdate.id, aUpdate.body, aUpdate.sheet, aUpdate.through);
        },

        // Chat, the console and the party's settings
        [&](const RequestChatLine& aLine) { aHost.tools.Say(loop, aSender, aLine.text); },
        [&](const RequestDifficulty& aSetting) { aHost.tools.SetDifficulty(loop, aSender, aSetting.value); },
        [&](const BugReportRequest& aReport) { aHost.tools.BugReport(loop, aSender, aReport.text, m_now); },
        [&](const DevCommandRequest& aCommand) { aHost.tools.DevCommand(loop, aSender, aCommand.line, aCommand.body); },

        // Time, rest, weather and travel
        [&](const WaitRequest& aRest) {
            aHost.ReportRest(
                aHost.time.RequestRest(loop, aSender, aRest, aHost.RestActors(aRest.action == RestAction::Start)));
        },
        [&](const TimeScaleRequest& aClock) {
            if (const auto* player = aHost.inventory.FindPlayer(aSender))
                aHost.time.ReportClock(loop, aSender, player->body, aClock.rate, aClock.combat);
        },
        [&](const SetTimeCommandRequest& aSet) {
            const auto command = aHost.time.Command(loop, aSender, aSet.minutes, aSet.weather);
            if (!command.empty())
                aHost.tools.Command(loop, aSender, command);
        },
        [&](const WeatherRegionRequest& aHere) { aHost.time.ReportRegion(loop, aSender, aHere.region); },
        [&](const RequestSpellWeather& aSpell) { aHost.time.CastWeather(loop, aSender, aSpell, facts(aSpell.caster)); },
        [&](const PartyTravelRequest& aTrip) { aHost.OnTravel(aSender, aTrip, m_now); },
        [&](const RequestMapChange& aEdit) { aHost.maps.Request(loop, aSender, facts(aEdit.player), aEdit); },

        // Quests, dialogue and scripts
        [&](const StoryEventRequest& aDeed) { aHost.quests.Request(loop, aSender, facts(aDeed.player), aDeed, m_now); },
        [&](const RequestDialogueVote& aVote) { aHost.dialogue.Request(loop, aSender, aVote); },
        [&](const RequestScreenAnswer& aAnswer) { aHost.scenes.Answer(loop, aSender, aAnswer); },
        [&](const RequestFollowerPress& aPress) {
            aHost.followers.Press({aSender, aPress}, facts(aPress.player), facts(aPress.target));
        },
        [&](const RequestScriptAction& aAction) { OrderScript(aHost, aSender, aAction); },
        [&](const RequestScriptPlace& aPlace) { m_live->scripts.RequestPlacement(loop, aSender, aPlace, m_now); },
        [&](const RequestReportSight& aReport) {
            m_live->scripts.Input()->sight.Report(aSender, facts(aReport.check.viewer), aReport);
        },
        [&](const RequestStatResult& aStat) {
            if (m_live->scripts.AnswerStat(loop, aSender, facts(aStat.body), aStat, m_now) == StatKind::Increment &&
                !aHost.visits.records.MiscStats(aSender, aStat.stats))
                m_live->scripts.Input()->Dropped(BodyDrop::Stat);
        },

        // Items and what holds them
        [&](const RequestTake& aTap) { static_cast<void>(aHost.OnTake(aSender, aTap, m_live->inventory)); },
        [&](const RequestGrab& aGrab) {
            aHost.inventory.OnGrab(aSender, aGrab, m_live->inventory, aHost.physics.Dragging(aSender), m_now);
        },
        [&](const RequestScriptGrab& aGrab) { aHost.inventory.OnScriptGrab(aSender, aGrab); },
        [&](const RequestRelease& aRelease) { aHost.inventory.OnRelease(aSender, aRelease); },
        [&](const RequestPose& aPose) { aHost.inventory.OnPose(aSender, aPose, m_now); },
        [&](const RequestAmount& aReport) { aHost.inventory.OnReport(aSender, aReport); },
        [&](const RequestAliasEdit& aReport) { aHost.inventory.OnAliasEdit(aSender, aReport); },
        [&](const RequestHolder& aMove) {
            if (aHost.visits.Playing(aSender))
                aHost.holders.Request(loop, aSender, aMove);
        },
        [&](const RequestOffence& aAlarm) {
            if (aHost.visits.Playing(aSender))
                aHost.crime.Request(loop, aSender, aAlarm, facts(aAlarm.player), facts(aAlarm.victim));
        },

        // Placed objects, traps and console edits of the world
        [&](const RequestObjectUse& aUse) { aHost.objects.Request(loop, aSender, facts(aUse.player), aUse); },
        [&](const RequestWorldCommand& aCommand) {
            aHost.objects.Command(loop, aSender, facts(aCommand.player), aCommand);
        },
        [&](const RequestBeastPoints& aPoints) {
            aHost.objects.BeastPoints(loop, aSender, facts(aPoints.player), aPoints);
        },
        [&](const RequestNpcMove& aMove) {
            aHost.objects.MoveNpc(loop, aSender, facts(aMove.player), facts(aMove.actor), aMove);
        },
        [&](const RequestTrapTouch& aTouch) {
            // The horse's driver steps its controller. Its health stays with the host.
            auto actor = facts(aTouch.target);
            actor.owner = aHost.GraphRole(aTouch.target).owner;
            aHost.objects.Contact(loop, aSender, actor, aTouch);
        },

        // What each game reports of the actors it runs
        [&](const RequestActorReport& aReport) { aHost.ReportActor(aSender, aReport); },
        [&](const RequestNpcRefresh& aBody) { aHost.actors.Refresh(aSender, aBody); },
        [&](const RequestAttributes& aChange) { aHost.actors.ReportValues(aSender, aChange); },
        [&](const RequestActorFactions& aRanks) { aHost.actors.ReportFactions(aSender, aRanks); },
        [&](const RequestRetireActor& aGone) {
            if (aHost.actors.Retire(aSender, aGone))
                aHost.Retire(aGone);
        },
        [&](const RequestPlayerFall& aFall) { aHost.Fall(aSender, aFall); },

        // Movement, bodies and animation
        [&](const RequestActorSample& aSample) {
            if (!aHost.physics.Tracking(aSample.body) && aHost.motion.OnSample(aSender, role(aSample.body), aSample) &&
                aSample.light)
                aHost.stealth.Light(aSender, aSample.body, facts(aSample.body), aSample.tick, *aSample.light);
        },
        [&](const RequestMotionEdit& aEdit) {
            if (!aHost.physics.Tracking(aEdit.sample.body))
                aHost.motion.OnEdit(aSender, role(aEdit.sample.body), aEdit);
        },
        [&](const RequestBodyEdit& aEdit) { aHost.physics.Edit(aSender, aEdit, m_now); },
        [&](const RequestBodySample& aSample) { aHost.physics.Sample(aSender, aSample, m_now); },
        [&](const RequestBodyRest& aBody) { aHost.physics.Answer(aSender, aBody, m_now); },
        [&](const RequestGraphPoint& aPoint) {
            aHost.graphs.OnPoint(aSender, aHost.GraphRole(aPoint.next.stream.body), aPoint);
        },
        [&](const RequestGraphRun& aRun) {
            aHost.graphs.OnRun(aSender, aHost.GraphRole(aRun.first.stream.body), aRun);
        },
        [&](const RequestGraphEnd& aStream) { aHost.graphs.OnEnd(aSender, aHost.GraphRole(aStream.body), aStream); },
        [&](const RequestGraphRefresh& aStream) { aHost.graphs.OnRefresh(aSender, aStream); },

        // Riding
        [&](const RequestHorseReport& aHorse) { aHost.ReportHorse(aSender, aHorse); },
        [&](const RequestRide& aPress) {
            aHost.mounts.Press(aSender, aPress, facts(aPress.horse), facts(aPress.rider));
        },
        [&](const RequestBoardingResult& aResult) {
            aHost.Drive(aHost.mounts.Result(aSender, aResult, facts(aResult.rider)));
        },
        [&](const RequestRideEnd& aEnd) { aHost.Drive(aHost.mounts.End(aSender, aEnd)); },

        // Fighting, kill moves, magic and being seen
        [&](const RequestFight& aFight) { aHost.ReportFight(aSender, aFight); },
        [&](const RequestStrike& aHit) {
            aHost.combat.Hit(aSender, aHit, facts(aHit.attacker), facts(aHit.victim),
                             aHost.mounts.RideFor(aHit.attacker), aHost.mounts.RideFor(aHit.victim));
        },
        [&](const RequestPair& aAttack) {
            aHost.pairs.Select(aSender, aAttack, facts(aAttack.attacker), facts(aAttack.victim));
        },
        [&](const RequestPairStep& aStep) {
            if (const auto dead = aHost.pairs.Step(aSender, aStep, facts(aStep.attacker), facts(aStep.victim)))
                aHost.EndLife(*dead, nullptr);
        },
        [&](const RequestBlow& aBlow) {
            if (const auto fatal = aHost.pairs.Finish(aSender, aBlow, facts(aBlow.attacker), facts(aBlow.victim)))
                aHost.EndLife(fatal->blow.victim, &*fatal);
        },
        [&](const RequestHandCast& aCast) {
            aHost.magic.Cast(aSender, aCast, facts(aCast.caster), facts(aCast.target));
        },
        [&](const RequestSpellFlight& aShot) { aHost.magic.Launch(aSender, aShot, facts(aShot.shooter)); },
        [&](const RequestSpellLanding& aEffect) {
            aHost.magic.Land(aSender, aEffect, facts(aEffect.caster), facts(aEffect.target),
                             aHost.mounts.RideFor(aEffect.caster), aHost.mounts.RideFor(aEffect.target), m_now);
        },
        [&](const RequestHealUse& aUse) {
            aHost.magic.Heal(aSender, aUse, facts(aUse.caster), facts(aUse.target), m_now);
        },
        [&](const RequestAuraState& aState) {
            aHost.magic.Effects(aSender, aState, facts(aState.body), facts(aState.commander));
        },
        [&](const RequestEffectBurst& aFlash) { aHost.magic.Flash(aSender, aFlash, facts(aFlash.body)); },
        [&](const RequestExposure& aSeen) {
            aHost.stealth.ExposureOf(aSender, aSeen.player, facts(aSeen.player.body), aSeen.tick);
        },
    };
    Dispatch(aRequest, handlers);
}
} // namespace Coop
