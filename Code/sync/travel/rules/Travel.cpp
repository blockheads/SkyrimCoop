#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <travel/rules/Travel.h>

namespace Coop
{
std::optional<TravelCell> GridCell(const Location& aPlace)
{
    const auto x = std::floor(static_cast<double>(aPlace.x) / 4096.0);
    const auto y = std::floor(static_cast<double>(aPlace.y) / 4096.0);
    // Exterior cells pack two signed coordinates. Check before converting a wire float.
    if (!(x >= INT16_MIN && x <= INT16_MAX && y >= INT16_MIN && y <= INT16_MAX))
        return {};
    return TravelCell{static_cast<int32_t>(x), static_cast<int32_t>(y)};
}

bool ValidDestination(const Destination& aTarget)
{
    auto point = aTarget.place;
    if (aTarget.space)
    {
        if (aTarget.space >= 0xff000000 || !GridCell(point))
            return false;
        point.cell = SubjectId{aTarget.space};
    }
    return ValidLocation(point) && point.cell < SubjectId{0xff000000};
}

bool ValidArrival(const Destination& aTarget)
{
    if (!ValidDestination(aTarget) || aTarget.place.cell == SubjectId{})
        return false;
    if (aTarget.place.cell < SubjectId{0xff000000})
        return true;
    const auto grid = GridCell(aTarget.place);
    return grid && aTarget.place.cell == GeneratedCell(aTarget.space, grid->x, grid->y);
}

bool InLandscape(const Landscape& aMap, const Destination& aTarget)
{
    const auto cell = GridCell(aTarget.place);
    return aMap.space && aMap.space == aTarget.space && cell &&
           std::ranges::find(aMap.cells, *cell) != aMap.cells.end();
}

bool SameArea(const Landscape& aMap, const Destination& aHere, const Destination& aTarget)
{
    if (aHere.space != aTarget.space)
        return false;
    return aHere.space ? InLandscape(aMap, aTarget) : aHere.place.cell == aTarget.place.cell;
}

bool OnDestination(const Destination& aHere, const Destination& aTarget)
{
    if (aHere.space != aTarget.space || (!aHere.space && aHere.place.cell != aTarget.place.cell))
        return false;
    return std::hypot(aHere.place.x - aTarget.place.x, aHere.place.y - aTarget.place.y) < 1.f &&
           std::abs(aHere.place.z - aTarget.place.z) <= 32.f;
}

TravelBlock CheckTravel(const std::optional<TravelConditions>& aConditions)
{
    if (!aConditions)
        return TravelBlock::Busy;
    const auto& facts = *aConditions;
    if (facts.combat)
        return TravelBlock::Combat;
    if (facts.enemies)
        return TravelBlock::Enemies;
    if (facts.encumbered)
        return TravelBlock::Weight;
    if (facts.damage)
        return TravelBlock::Damage;
    if (facts.airborne)
        return TravelBlock::Air;
    return facts.allowed ? TravelBlock::None : TravelBlock::Busy;
}

FastTravelDecision DecideFastTravel(std::span<const PlayerId> aFighting, PlayerId aWaiting, uint64_t aSince,
                                    uint64_t aNow)
{
    if (!aFighting.empty())
        return {TravelOrder::Refuse, std::ranges::min(aFighting), TravelBlock::Combat};
    if (aWaiting == PlayerId{})
        return {TravelOrder::Start};
    if (aNow >= aSince && aNow - aSince >= 10000)
        return {TravelOrder::Refuse, aWaiting, TravelBlock::Busy};
    return {TravelOrder::Check};
}

std::string TravelRefusal(std::string_view aName, TravelBlock aReason)
{
    const std::string text(aName);
    switch (aReason)
    {
    case TravelBlock::Combat:
        return text + " is in combat. The party cannot fast travel.";
    case TravelBlock::Enemies:
        return text + " has enemies nearby. The party cannot fast travel.";
    case TravelBlock::Damage:
        return text + " is taking damage and cannot fast travel.";
    case TravelBlock::Weight:
        return text + " is carrying too much to fast travel.";
    case TravelBlock::Air:
        return text + " is in the air. Wait until they land to fast travel.";
    case TravelBlock::Busy:
        return text + " is not ready to fast travel.";
    case TravelBlock::None:
        return {};
    }
    return {};
}

bool HoldsMove(const TravelRequest& aRequest)
{
    return aRequest.number && (aRequest.event == TravelEvent::Fast || aRequest.event == TravelEvent::Door ||
                               aRequest.event == TravelEvent::Depart || aRequest.event == TravelEvent::Story);
}

bool NewDeparture(const TravelRequest& aRequest, const Traveler& aMember, uint64_t aPrevious)
{
    if (aRequest.body != aMember.body || aRequest.number <= aPrevious || aRequest.trip != ActionId{} ||
        !ValidDestination(aRequest.target))
        return false;
    switch (aRequest.event)
    {
    case TravelEvent::Fast:
        return aMember.alive;
    case TravelEvent::Story:
    case TravelEvent::Depart:
    case TravelEvent::Door:
        return true;
    case TravelEvent::Gather:
    case TravelEvent::Forced:
        return ValidArrival(aRequest.target);
    default:
        return false;
    }
}

TravelOrder DecideDeparture(const TravelRequest& aRequest, const Destination& aHost, const Landscape& aMap)
{
    // A forced move or a gather reports where the leader already stands.
    if (aRequest.event == TravelEvent::Forced || aRequest.event == TravelEvent::Gather)
        return TravelOrder::Settle;
    if (aRequest.event == TravelEvent::Story)
        return TravelOrder::Story;
    if (aRequest.event == TravelEvent::Fast)
        return TravelOrder::Check;
    if (aRequest.event == TravelEvent::Depart && SameArea(aMap, aHost, aRequest.target))
        return TravelOrder::Personal;
    return TravelOrder::Start;
}

bool AwaitingLeader(TravelOrder aOrder)
{
    return aOrder == TravelOrder::Start || aOrder == TravelOrder::Story;
}

bool LeadsArrival(const Journey& aTrip, PlayerId aPlayer, const TravelRequest& aReport)
{
    return AwaitingLeader(aTrip.order) && aTrip.leader == aPlayer && aReport.trip == aTrip.trip &&
           aReport.number == aTrip.number && ValidArrival(aReport.target);
}

OrderStep DecideOrder(const Journey& aOrder, PlayerId aLocal, ActionId aLatest, const Landing* apMove,
                      ActionId aLastDeed)
{
    if (aOrder.order == TravelOrder::CancelRecall)
        return apMove && apMove->journey.order == TravelOrder::Recall && apMove->journey.trip == aOrder.trip
                   ? OrderStep::Cancel
                   : OrderStep::Ignore;
    if (aOrder.trip == ActionId{})
        return OrderStep::Ignore;
    // A refusal releases one native move by its number, even if its target could not be resolved.
    if (aOrder.order == TravelOrder::Refuse)
        return OrderStep::Refuse;
    if (!ValidDestination(aOrder.target))
        return OrderStep::Ignore;
    switch (aOrder.order)
    {
    case TravelOrder::Check:
        return aOrder.trip > aLatest ? OrderStep::Check : OrderStep::Ignore;
    case TravelOrder::Personal:
        return OrderStep::Release;
    case TravelOrder::Deed:
        // A deed queued during a map vote cannot supersede that vote's earlier action id.
        return aOrder.leader == aLocal && aOrder.trip > aLatest && aOrder.trip > aLastDeed ? OrderStep::Deed
                                                                                          : OrderStep::Ignore;
    case TravelOrder::Settle:
        if (apMove && apMove->journey.trip == aOrder.trip && AwaitingLeader(apMove->journey.order))
            return OrderStep::Settle;
        break;
    case TravelOrder::Start:
    case TravelOrder::Story:
    case TravelOrder::Recall:
        break;
    default:
        return OrderStep::Ignore;
    }
    if (aOrder.trip <= aLatest)
        return OrderStep::Ignore;
    return aOrder.leader == aLocal ? OrderStep::Lead : OrderStep::Follow;
}

TravelLandingStep DecideLanding(const Landing& aMove, const std::optional<Destination>& aHere, uint64_t aNow,
                          bool aRiding)
{
    if (!aHere || aMove.issued || (!aMove.attempts && aNow < aMove.retry))
        return TravelLandingStep::Wait;
    const auto& target = aMove.journey.target;
    if (aMove.journey.order == TravelOrder::Deed)
        return aNow < aMove.retry ? TravelLandingStep::Wait : TravelLandingStep::Follow;
    if (aMove.arrived)
    {
        // A delayed confirmation cannot pull a follower back after it walked off the arrival spot.
        if (!OnDestination(*aHere, *aMove.arrived))
            return TravelLandingStep::Done;
        if (AwaitingLeader(aMove.journey.order))
            return TravelLandingStep::Wait;
        // The first load settled on the terrain. Correct in place, without replaying the load.
        if (aHere->space == target.space &&
            (target.space ? GridCell(aHere->place) == GridCell(target.place) : aHere->place.cell == target.place.cell))
            return aRiding ? TravelLandingStep::Done : TravelLandingStep::Align;
    }
    if (OnDestination(*aHere, target) && (!target.space || GridCell(aHere->place) == GridCell(target.place)))
    {
        // The saddle owns the rider's position. Never warp it independently or wait for a dismount.
        if (aRiding)
            return AwaitingLeader(aMove.journey.order) ? TravelLandingStep::Wait : TravelLandingStep::Done;
        return TravelLandingStep::Align;
    }
    // A long load or a second redirect is not evidence that the trip ended.
    return aNow < aMove.retry ? TravelLandingStep::Wait : TravelLandingStep::Follow;
}
} // namespace Coop
