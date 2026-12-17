#include <mounts/RideCallTypes.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/LocalRide.h>
#include <mounts/rules/Passenger.h>

namespace Coop
{
bool CanReserveSeat(const RideDesk& aDesk)
{
    return aDesk.accepting && !aDesk.call && !aDesk.starting && !aDesk.reserved &&
           (!aDesk.offer || aDesk.offer == OfferPhase::Waiting);
}

bool CanPressRide(const RideDesk& aDesk, const Horse* apHorse, ActorLife aHorse, ActorLife aLocal, ActorLife aRider)
{
    return CanReserveSeat(aDesk) && !aDesk.occupied && CanBeginRide(apHorse, aHorse, aLocal, aRider);
}

bool CanPressSeat(const RideDesk& aDesk, const Horse* apHorse, ActorLife aHorse, ActorLife aDriver, PlayerId aPlayer,
                  ActorLife aLocal)
{
    return CanReserveSeat(aDesk) && !aDesk.occupied && !aDesk.waiting &&
           CanBoardRide(apHorse, aHorse, aDriver, aPlayer, aLocal);
}

bool CanSendPress(const RidePress& aPress, ActorLife aLocal)
{
    return aPress.rider == aLocal;
}

StartPlan DecideStart(const RideStart& aStart, const SeatAttempt* apAttempt, ActorLife aLocal)
{
    const bool current = CanSendPress(aStart.press, aLocal);
    return {apAttempt != nullptr, current, current ? aStart.phase : DriverPhase::Refused};
}

AdoptStep DecideAdoption(WorldId aWorld, ActorLife aLocal, const HorseReport& aReport, const Horse* apCurrent,
                         const SeatView& aSeen)
{
    if (!CanAdoptRide(aWorld, aLocal, aReport.horse, aSeen))
        return AdoptStep::Ignore;
    return HorseChanged(apCurrent, aReport) ? AdoptStep::Report : AdoptStep::Adopt;
}

std::optional<ActorLife> AttachedHorse(const RideStart* apStart, const RideLink* apLink, const Horse* apLinkHorse,
                                       ActorLife aLocal)
{
    // Even a refused rider needs the native pair until it can be released safely.
    if (apStart && apStart->phase != DriverPhase::Detached)
        return apStart->press.horse;
    if (!apLink || apLink->phase != LinkPhase::Linked || apLink->link.rider != aLocal || !apLink->link.press ||
        apLink->link.action != ActionId{} || !DetachedRide(apLinkHorse, apLink->link))
        return {};
    return apLink->link.horse;
}

bool RidesAlong(const RideLink* apLink, ActorLife aLocal)
{
    // A local passenger's link carries the accepted boarding action. A driver has only a press.
    return apLink && apLink->phase == LinkPhase::Linked && apLink->link.rider == aLocal && apLink->installed &&
           apLink->link.action != ActionId{};
}

DetachPlan DecideDetach(const Interaction& aLink, const DetachFacts& aFacts)
{
    const auto* row = aFacts.row;
    if (aLink.world != aFacts.world || aLink.rider != aFacts.local ||
        (row && (row->link != aLink || row->phase != LinkPhase::Linked)))
        return {};
    DetachPlan plan;
    const auto* start = aFacts.start;
    plan.detachDriver = start && MatchesStart(start->press, aLink) && (!start->link || start->link == aLink);
    plan.refuseResult = plan.detachDriver && aFacts.result && aFacts.result->id == start->grant;
    plan.cancelOffer = aFacts.attempt && aFacts.attempt->offer.id == aLink.action;
    if (!row)
    {
        // The between-frames pass may already have released both native bindings.
        plan.end = DetachedRide(aFacts.horse, aLink);
        return plan;
    }
    plan.endLink = true;
    // A seat result still waiting to be sent becomes the refusal. The host then has no ride to end.
    if (aFacts.result && aFacts.result->id == row->action)
        plan.refuseResult = true;
    else if (row->action != ActionId{})
        plan.end = row->action;
    return plan;
}

SeatOutcome FinalOutcome(const BoardingResult& aResult, const SeatAttempt* apAttempt)
{
    return apAttempt && apAttempt->cancelled && apAttempt->offer.id == aResult.id ? SeatOutcome::Refused
                                                                                  : aResult.outcome;
}

RideOfferStep DecideOffer(const Boarding& aOffer, PlayerId aPlayer, const std::optional<RidePress>& aWaiting,
                          bool aStarting)
{
    if (aOffer.player != aPlayer)
        return RideOfferStep::Ignore;
    return aWaiting && aWaiting->number == aOffer.press && !aStarting ? RideOfferStep::Wait : RideOfferStep::Decline;
}

GrantStep DecideGrant(const RideStart& aStart, const Horse& aHorse, PlayerId aPlayer, ActorLife aLocal)
{
    if (aStart.press.horse != aHorse.body)
        return GrantStep::Keep;
    const auto* start = std::get_if<Starting>(&aHorse.state);
    const auto* ride = std::get_if<Driven>(&aHorse.state);
    const Driver local{aPlayer, aLocal, aStart.press.number};
    if (start && start->driver == local)
        return GrantStep::Grant;
    if (ride && ride->driver == local && aHorse.ride == aStart.grant)
        return GrantStep::Accept;
    return aStart.grant != ActionId{} || aHorse.ride != aStart.press.rideSeen ? GrantStep::Refuse : GrantStep::Keep;
}

GrantStep DecideSeatGrant(const SeatAttempt& aAttempt, const Horse& aHorse, PlayerId aPlayer)
{
    if (aAttempt.offer.horse != aHorse.body)
        return GrantStep::Keep;
    const auto* ride = std::get_if<Driven>(&aHorse.state);
    if (!ride)
        return GrantStep::Refuse;
    const auto seat = ride->passengers.find(aPlayer);
    if (seat != ride->passengers.end() && seat->second.boarding == aAttempt.offer.id)
        return GrantStep::Accept;
    return aHorse.ride != aAttempt.offer.ride ? GrantStep::Refuse : GrantStep::Keep;
}

bool LosesBody(const RidePress& aPress, ActorLife aRetired)
{
    return aPress.horse == aRetired || aPress.rider == aRetired;
}

bool DropsReins(const SeatView& aSeen, const std::optional<Interaction>& aLink)
{
    return aSeen.steering && aSeen.link && aLink == aSeen.link;
}

bool DropsReins(const SeatView& aSeen, ActionId aBoarding)
{
    return aSeen.steering && aSeen.link && aSeen.link->action == aBoarding;
}

bool CanPresentSeat(const Seat& aSeat, const RideStart* apStart, const RideLink* apLink)
{
    if (apStart && apStart->press.horse == aSeat.horse)
        return false;
    // This rider has already got off. Never put them back for the same boarding.
    return !apLink || apLink->phase != LinkPhase::OnFoot || apLink->action != aSeat.action;
}

bool CanLinkSeat(const Seat& aSeat, ActorLife aLocal, const SeatView& aSeen)
{
    return aSeen.link || aSeat.rider != aLocal;
}

std::vector<Saddle> OrphanedBindings(const SeatView& aSeen, ActionId aAction)
{
    std::vector<Saddle> result;
    for (const auto& binding : {aSeen.controller, aSeen.graph})
        if (binding && binding->link.action == aAction && binding->link != aSeen.link &&
            (result.empty() || result.front() != *binding))
            result.push_back(*binding);
    return result;
}

BindingStep DecideBinding(const RideLink& aRecord, const SeatView& aSeen)
{
    if (!aRecord.lastAttempt || aSeen.pending)
        return BindingStep::Keep;
    if (Installed(aSeen))
        return BindingStep::Settle;
    return aRecord.installed == aRecord.lastAttempt ? BindingStep::Release : BindingStep::Keep;
}

CleanupEnd DecideCleanupEnd(bool aForgetting, const RideLink& aRecord, LinkPhase aBefore, bool aLinked,
                            ActorLife aLocal)
{
    const bool forget = aForgetting || (aRecord.phase == LinkPhase::Ending && !aLinked);
    const bool left = aRecord.phase == LinkPhase::OnFoot || forget;
    return {forget, aBefore != LinkPhase::OnFoot && left && aRecord.link.rider != aLocal};
}

bool NeedsPassengerLanding(const RideLink& aRecord, const SeatView& aSeen, ActorLife aLocal)
{
    return aRecord.link.rider == aLocal && aSeen.nodes;
}

bool CanOfferSeat(bool aDeadHorse, bool aRiding)
{
    return !aDeadHorse && !aRiding;
}

bool AsksForRide(const std::optional<RidePress>& aApproach, ActorLife aHorse, ActorLife aRider, ActorLife aPlayer)
{
    // 39669 can retry a refusal on each approach update. No second activation or host claim.
    return aRider == aPlayer && !(aApproach && aApproach->horse == aHorse && aApproach->rider == aPlayer);
}

bool WatchesLink(bool aInstalling, ActorLife aRider, ActorLife aPlayer)
{
    return aInstalling || aRider == aPlayer;
}

std::optional<LinkClaim> ClaimLink(const LinkSeen& aSeen)
{
    LinkClaim claim{aSeen.link};
    auto& link = claim.link;
    const auto& installing = aSeen.installing;
    const auto& approach = aSeen.approach;
    if (aSeen.soloPress)
    {
        if (approach || installing || link.rider != aSeen.player)
            return {};
        claim.solo = true;
        link.press = aSeen.soloPress;
        return claim;
    }
    if (installing && installing->world == link.world && installing->rider == link.rider &&
        installing->horse == link.horse)
    {
        link.press = installing->press;
        link.action = installing->action;
        return claim;
    }
    if (approach && approach->rider == link.rider && approach->horse == link.horse)
    {
        link.press = approach->number;
        claim.endsApproach = true;
        return claim;
    }
    return {};
}

HorseSighting DecideHorseSighting(const HorseReading& aSeen, ActorLife aPlayer)
{
    // Death retires the ride. A loaded carcass must not report a new free horse every frame.
    if (aSeen.dead || (aSeen.occupied && (aSeen.tracked || !aSeen.rider)))
        return HorseSighting::Skip;
    return aSeen.occupied && aSeen.rider == aPlayer ? HorseSighting::Solo : HorseSighting::Report;
}

SaddleExit DecideSaddleExit(const SaddleReading& aSeen)
{
    if (!aSeen.local)
        return aSeen.sitState == 4 ? SaddleExit::FinishDismount : SaddleExit::None;
    return aSeen.quickStarted && aSeen.sitState == 3 && !aSeen.gettingOnOff ? SaddleExit::EndRide : SaddleExit::None;
}

std::vector<Interaction> DismountOrder(std::span<const SeatedRider> aRiders)
{
    std::vector<Interaction> order;
    order.reserve(aRiders.size());
    for (const bool passengers : {true, false})
        for (const auto& rider : aRiders)
            if (rider.passenger == passengers)
                order.push_back(rider.link);
    return order;
}
} // namespace Coop
