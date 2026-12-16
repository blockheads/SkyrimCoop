#include <travel/rules/Leash.h>
#include <travel/rules/Members.h>

namespace Coop
{
bool CanVote(const Traveler& aPlayer)
{
    return aPlayer.alive;
}

Welcome DecideWelcome(PlayerId aPlayer, PlayerId aHost, bool aAlive, bool aAtHost, const TravelVote* apVote)
{
    // Join runs after the player installed the world. A guest still transferring a save is not a voter.
    return {aPlayer != aHost && aAtHost && aAlive, apVote && aAlive};
}

bool CanMoveGuest(const GuestMove& aMove, PlayerId aHost, const TravelMember* apMember)
{
    return apMember && aMove.player != aHost && apMember->player.body == aMove.body && ValidDestination(aMove.target);
}

TravelLeave DecideLeave(PlayerId aPlayer, const TravelVote* apVote, const Journey* apTrip)
{
    // There can be no more correction. Let followers finish the already ordered trip.
    return {apVote && apVote->trip.leader == aPlayer,
            apTrip && apTrip->leader == aPlayer && AwaitingLeader(apTrip->order)};
}

LifeChange DecideLifeChange(const TravelMember& aMember, PlayerId aPlayer, ActorLife aBody, bool aAlive,
                            const TravelVote* apVote)
{
    const bool replaced = aMember.player.body != aBody;
    if (!replaced && aMember.player.alive == aAlive)
        return {.joining = aMember.joining};
    LifeChange change{true, replaced, aMember.joining && aAlive};
    if (!apVote)
        return change;
    if (apVote->trip.leader == aPlayer)
        change.voter = VoterStep::Refuse;
    else
        change.voter = aAlive ? VoterStep::Ask : VoterStep::Drop;
    return change;
}

bool WalkedTo(const TravelMember& aMember, const std::optional<Location>& aPlace)
{
    // Worldspace changes come from travel. Walking within one uses the accepted motion stream.
    return aPlace && aPlace != aMember.sample && aMember.player.here && !aMember.joining &&
           aMember.moving == ActionId{};
}

namespace
{
RequestStep DecideUnreachable(const TravelRequest& aRequest, PlayerId aSender, const TravelMember& aMember,
                              const TravelDesk& aDesk)
{
    if (aSender == aDesk.host || aRequest.trip == ActionId{})
        return RequestStep::Ignore;
    const bool story = aMember.moving == aRequest.trip && aRequest.trip == aDesk.story;
    const bool deed = aMember.deed == aRequest.trip && aMember.moving == ActionId{};
    if (!story && !deed)
        return RequestStep::Ignore;
    // Use the join recall once the host has landed. A stale failure cannot start a journey.
    return aMember.player.alive ? RequestStep::Rejoin : RequestStep::Abandon;
}

RequestStep DecideAnswer(const TravelRequest& aRequest, PlayerId aSender, const TravelVote* apVote,
                         std::span<const PlayerId> aFighting)
{
    if (!apVote || aRequest.trip != apVote->trip.trip || aRequest.block > TravelBlock::Busy)
        return RequestStep::Ignore;
    const auto expected = apVote->waiting.find(aSender);
    if (expected == apVote->waiting.end() || expected->second != aRequest.body)
        return RequestStep::Ignore;
    if (aRequest.block != TravelBlock::None)
        return RequestStep::Block;
    return aFighting.empty() ? RequestStep::Clear : RequestStep::Fight;
}
} // namespace

RequestStep DecideRequest(const TravelRequest& aRequest, PlayerId aSender, const TravelMember* apMember,
                          const TravelDesk& aDesk, std::span<const PlayerId> aFighting)
{
    if (!apMember || apMember->player.body != aRequest.body || !aDesk.hostHere)
        return RequestStep::Decline;
    const bool fresh = aRequest.number > apMember->last;
    switch (aRequest.event)
    {
    case TravelEvent::Story:
        // Only the host's own script can move the whole party.
        if (aSender != aDesk.host)
            return RequestStep::Decline;
        break;
    case TravelEvent::Unreachable:
        return DecideUnreachable(aRequest, aSender, *apMember, aDesk);
    case TravelEvent::Here:
        return apMember->moving == ActionId{} && ValidArrival(aRequest.target) ? RequestStep::Stand
                                                                               : RequestStep::Ignore;
    case TravelEvent::Checked:
        return DecideAnswer(aRequest, aSender, aDesk.vote, aFighting);
    case TravelEvent::Denied:
        return fresh && apMember->player.alive && aRequest.block > TravelBlock::None &&
                       aRequest.block <= TravelBlock::Busy
                   ? RequestStep::Deny
                   : RequestStep::Ignore;
    case TravelEvent::Arrived:
        return RequestStep::Arrive;
    case TravelEvent::LeashOn:
        return fresh ? RequestStep::LeashOn : RequestStep::Ignore;
    case TravelEvent::LeashOff:
        return fresh ? RequestStep::LeashOff : RequestStep::Ignore;
    case TravelEvent::ToggleLeash:
        if (!fresh)
            return RequestStep::Ignore;
        return aDesk.leash ? RequestStep::LeashOff : RequestStep::LeashOn;
    default:
        break;
    }
    return NewDeparture(aRequest, apMember->player, apMember->last) ? RequestStep::Depart : RequestStep::Decline;
}

TravelOpening PlanJourney(ActionId aTrip, PlayerId aLeader, const TravelRequest& aRequest, const Destination& aHost,
                          const Landscape& aMap)
{
    const auto order = DecideDeparture(aRequest, aHost, aMap);
    return {{aTrip, aLeader, aRequest.number, order, aRequest.target, aRequest.event == TravelEvent::Fast},
            aRequest.event == TravelEvent::Depart,
            order == TravelOrder::Settle,
            aRequest.event == TravelEvent::Gather ? "/tpa" : ""};
}

bool ReplacesVote(TravelOrder aOrder, PlayerId aLeader, const TravelVote* apVote)
{
    // A new target replaces the same player's pending marker, even for a personal move.
    return apVote && (aOrder != TravelOrder::Personal || apVote->trip.leader == aLeader);
}

FastTravelDecision DecideTravelVote(const TravelVote& aVote, std::span<const PlayerId> aFighting, uint64_t aNow)
{
    const auto waiting = aVote.waiting.empty() ? PlayerId{} : aVote.waiting.begin()->first;
    return DecideFastTravel(aFighting, waiting, aVote.since, aNow);
}

TravelMember JoinTrip(const TravelMember& aMember, PlayerId aPlayer, const Journey& aTrip)
{
    auto member = aMember;
    member.joining = false;
    member.returning.reset();
    member.recall = {};
    member.moving = aTrip.trip;
    if (aTrip.order == TravelOrder::Settle && aPlayer == aTrip.leader)
    {
        member.moving = {};
        member.player.here = aTrip.target;
    }
    return member;
}

ArrivalDecision DecideArrival(const TravelMember& aMember, PlayerId aPlayer, const TravelRequest& aReport,
                              const Journey* apTrip)
{
    if (aReport.trip == ActionId{} || !ValidArrival(aReport.target))
        return {};
    if (const auto& trip = aMember.returning; trip && aReport.trip == trip->move.trip)
    {
        const bool landed = !trip->landed && !aReport.number && OnDestination(aReport.target, trip->move.target);
        return {landed ? ArrivalStep::Returned : ArrivalStep::Ignore};
    }
    if (aReport.trip == aMember.recall && !aReport.number)
        return {ArrivalStep::Recalled};
    if (!apTrip || aReport.trip != aMember.moving || aReport.trip != apTrip->trip || aReport.number != apTrip->number)
        return {};
    if (!LeadsArrival(*apTrip, aPlayer, aReport))
        return {ArrivalStep::Landed};
    return {ArrivalStep::Led, apTrip->fast ? aReport.hours : 0.f};
}

bool InTransit(const TravelMember* apMember)
{
    // A vote alone leaves the current camera in place.
    return !apMember || !apMember->player.here || apMember->joining || apMember->moving != ActionId{} ||
           apMember->recall != ActionId{} || (apMember->returning && !apMember->returning->landed);
}

std::optional<Destination> SettledPlace(const TravelMember* apMember, const TravelVote* apVote)
{
    // A vote already owns an earlier trip number. Do not overtake it with a private return.
    if (apVote || !apMember || apMember->moving != ActionId{} || apMember->joining || apMember->recall != ActionId{} ||
        !apMember->player.here || !ValidArrival(*apMember->player.here))
        return {};
    return apMember->player.here;
}

bool ReturnExpired(const TravelMember& aMember, uint64_t aNow)
{
    return aMember.returning && !aMember.returning->landed && aNow >= aMember.since && aNow - aMember.since >= 30000;
}

bool CanKeepTogether(const TravelMember* apHost, const TravelVote* apVote)
{
    return !apVote && apHost && apHost->player.here;
}

Survey DecideSurvey(const Destination& aHost, SubjectId aCenter, uint32_t aSpace, std::optional<uint64_t> aDue,
                    uint64_t aNow)
{
    const bool crossed = aCenter != aHost.place.cell || aSpace != aHost.space;
    if (!crossed && (!aDue || aNow < *aDue))
        return {false, aDue};
    return {true, aHost.space && crossed ? std::optional{aNow + 1000} : std::nullopt};
}

std::optional<uint64_t> SurveyBy(std::optional<uint64_t> aDue, const Leash& aLeash)
{
    const auto deadline = LeashDeadline(aLeash);
    return deadline && (!aDue || *deadline < *aDue) ? deadline : aDue;
}
} // namespace Coop
