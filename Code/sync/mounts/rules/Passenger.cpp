#include <mounts/rules/Passenger.h>

namespace Coop
{
namespace
{
Seat DriverSeat(const Horse& aHorse, const Driven& aRide)
{
    const auto& driver = aRide.driver;
    return {aHorse.body, driver.body, driver.body, aHorse.ride, aHorse.ride, aRide.seatTick, driver.press};
}
} // namespace

std::vector<Seat> Seats(const Horse& aHorse)
{
    std::vector<Seat> result;
    if (const auto* ride = std::get_if<Driven>(&aHorse.state))
    {
        const auto& driver = ride->driver;
        result.push_back(DriverSeat(aHorse, *ride));
        for (const auto& [player, seat] : ride->passengers)
            result.push_back(
                {aHorse.body, seat.body, driver.body, aHorse.ride, seat.boarding, seat.seatTick, driver.press});
    }
    if (const auto* npc = std::get_if<NpcRide>(&aHorse.state))
        result.push_back({aHorse.body, npc->rider, npc->rider, aHorse.ride, aHorse.ride});
    return result;
}

bool MatchesNodes(WorldId aWorld, ActorLife aRider, ActorLife aHorse, const MountNodes& aNodes)
{
    const auto& rider = aNodes.rider;
    const auto& horse = aNodes.horse;
    return rider.world == aWorld && horse.world == aWorld && rider.body == aRider && horse.body == aHorse &&
           rider.registration && rider.graph && rider.model && horse.registration && horse.graph && horse.model;
}

bool Installed(const SeatView& aView)
{
    return aView.link && aView.nodes && aView.controller == Saddle{*aView.link, *aView.nodes} &&
           aView.graph == aView.controller;
}

SeatResolution ResolveSeat(const SeatAttempt& aAttempt, const SeatView& aSeen)
{
    // A pending native call belongs to this offer only after installation starts.
    if (aAttempt.phase == OfferPhase::Waiting && !aAttempt.cancelled)
        return {};
    if (aAttempt.phase != OfferPhase::Waiting && aSeen.pending)
        return {};
    if (aAttempt.phase == OfferPhase::Reported)
        return {.clearAttempt = aAttempt.cancelled};

    const auto& offer = aAttempt.offer;
    const bool seated = !aAttempt.cancelled && aSeen.link && aSeen.link->action == offer.id &&
                        aSeen.link->rider == offer.rider && aSeen.link->horse == offer.horse && aSeen.nativeStarted &&
                        Installed(aSeen) && aSeen.sitState == 3;
    const auto outcome = seated ? SeatOutcome::Seated : SeatOutcome::Refused;
    return {BoardingResult{offer.horse, offer.rider, offer.id, outcome, aSeen.tick}, !seated};
}

bool HoldsSlot(const Seat& aSeat, const Interaction& aLink)
{
    return aLink.rider == aSeat.driver && aLink.horse == aSeat.horse &&
           (aLink.action == aSeat.ride ||
            (aLink.action == ActionId{} && aLink.press && aLink.press == aSeat.driverPress));
}

Reins DecideReins(const Seat& aSeat, ActorLife aLocal, const SeatView& aSeen)
{
    if (!aSeen.link || aSeen.exitPlaying || aSeen.link->rider != aSeat.rider || aSeen.link->horse != aSeat.horse)
        return {};
    const bool local = aSeat.rider == aLocal;
    if (aSeat.driver != aSeat.rider)
    {
        if (local && aSeen.steering && aSeen.link->action == aSeat.action && aSeen.slot &&
            HoldsSlot(aSeat, *aSeen.slot))
            return {false, false};
        return {};
    }
    if (!HoldsSlot(aSeat, *aSeen.link) || (aSeen.slot && aSeen.slot != aSeen.link))
        return {};
    return {!aSeen.slot, aSeen.steering != local ? std::optional{local} : std::nullopt};
}

std::optional<MountNodes> BoardingNodes(WorldId aWorld, ActorLife aRider, const Horse& aHorse, const SeatView& aView)
{
    // PutOnMount fills an empty slot, which would make the passenger the native driver.
    const auto* ride = std::get_if<Driven>(&aHorse.state);
    if (!ride || !aView.slot || aView.slot->world != aWorld || !HoldsSlot(DriverSeat(aHorse, *ride), *aView.slot))
        return {};
    if (aView.pending || !aView.nodes || !MatchesNodes(aWorld, aRider, aHorse.body, *aView.nodes))
        return {};
    return aView.nodes;
}

SeatStep DecidePassengerSeat(const Seat& aSeat, const SeatView& aView, std::optional<uint64_t> aPlayback,
                             const Saddle* apLastAttempt)
{
    if (!aView.nodes || aView.exitPlaying || aView.pending)
        return SeatStep::Wait;
    if (aSeat.rider != aSeat.driver && (!aView.slot || !HoldsSlot(aSeat, *aView.slot)))
        return SeatStep::Wait;
    if (!aView.link)
        return aSeat.rider == aSeat.driver && aView.slot ? SeatStep::Wait : SeatStep::Link;
    if ((aView.link->action != aSeat.action && !HoldsSlot(aSeat, *aView.link)) || aView.link->rider != aSeat.rider ||
        aView.link->horse != aSeat.horse)
        return SeatStep::Wait;
    if (Installed(aView) || aView.soloSeat)
        return SeatStep::Done;
    if (apLastAttempt && *apLastAttempt == Saddle{*aView.link, *aView.nodes})
        return SeatStep::Wait;
    if (!aView.slot || !HoldsSlot(aSeat, *aView.slot) || !aPlayback || *aPlayback < aSeat.tick || !aView.seatedPose)
        return SeatStep::Wait;
    return SeatStep::Seat;
}
} // namespace Coop
