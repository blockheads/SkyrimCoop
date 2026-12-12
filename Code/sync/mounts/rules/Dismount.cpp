#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/Passenger.h>

namespace Coop
{
RideExit DecideRideEnd(PlayerId aSender, const Horse& aHorse, const RideEnd& aEnd)
{
    if (aHorse.body != aEnd.horse)
        return RideExit::Ignore;
    const auto* start = std::get_if<Starting>(&aHorse.state);
    const auto* ride = std::get_if<Driven>(&aHorse.state);
    if (!start && !ride)
        return RideExit::Ignore;
    const auto& driver = ride ? ride->driver : start->driver;
    if (driver.player == aSender && driver.body == aEnd.rider && aHorse.ride == aEnd.action)
        return RideExit::EndRide;
    if (!ride)
        return RideExit::Ignore;
    const auto seat = ride->passengers.find(aSender);
    if (seat != ride->passengers.end() && seat->second.body == aEnd.rider && seat->second.boarding == aEnd.action)
        return RideExit::RemovePassenger;
    return RideExit::Ignore;
}

std::optional<ActionId> DetachedRide(const Horse* apHorse, const Interaction& aLink)
{
    if (!apHorse || apHorse->body != aLink.horse)
        return {};
    const auto* ride = std::get_if<Driven>(&apHorse->state);
    if (!ride)
        return {};
    if (ride->driver.body == aLink.rider && ride->driver.press == aLink.press)
        return apHorse->ride;
    for (const auto& [player, seat] : ride->passengers)
        if (seat.body == aLink.rider && seat.boarding == aLink.action)
            return seat.boarding;
    return {};
}

DriverPhase RefuseDriver(DriverPhase aPhase)
{
    // A second refusal cannot restart the end of an already interrupted pair.
    return aPhase == DriverPhase::EndingPair ? aPhase : DriverPhase::Refused;
}

DriverPhase DetachDriver(DriverPhase aPhase)
{
    if (aPhase == DriverPhase::Starting)
        return DriverPhase::Detached;
    return aPhase == DriverPhase::Reported ? DriverPhase::Refused : aPhase;
}

std::optional<SeatOutcome> ResolveDriver(const RideStart& aStart, const SeatView& aSeen)
{
    if (aStart.grant == ActionId{})
        return {};
    if (aStart.phase == DriverPhase::Detached)
        return SeatOutcome::Refused;
    if (aStart.phase != DriverPhase::Starting || aSeen.pending || aSeen.gettingOnOff || aSeen.riderPairClip)
        return {};
    if (aStart.link && aStart.link == aSeen.link && aSeen.sitState == 3 && Installed(aSeen))
        return SeatOutcome::Seated;
    return SeatOutcome::Refused;
}

RefusedStep DecideRefusedRide(const RidePress& aPress, const std::optional<Interaction>& aOriginal,
                              const SeatView& aSeen, bool aEnded)
{
    if (!aSeen.link)
        return aSeen.pending || aSeen.gettingOnOff ? RefusedStep::Wait : RefusedStep::Done;
    if (!MatchesStart(aPress, *aSeen.link) || (aOriginal && aOriginal != aSeen.link))
        return RefusedStep::Done;
    if (aSeen.gettingOnOff || aSeen.pending)
        return RefusedStep::Wait;
    if (aSeen.riderPairClip)
        return aEnded ? RefusedStep::Wait : RefusedStep::EndPair;
    return RefusedStep::Stop;
}

namespace
{
bool StillRiding(const RideLink& aRecord, const Horse* apHorse, const std::optional<RideStart>& aStart,
                 const std::optional<SeatAttempt>& aAttempt)
{
    const auto& link = aRecord.link;
    if (aStart && aStart->link == link)
        return true;
    if (aAttempt && !aAttempt->cancelled && link.action == aAttempt->offer.id)
        return true;
    if (!apHorse || apHorse->body != link.horse)
        return false;
    for (const auto& seat : Seats(*apHorse))
        if (seat.rider == link.rider && seat.action == aRecord.action)
            return true;
    return false;
}
} // namespace

LinkCleanup DecideCleanup(const RideLink& aRecord, const SeatView& aSeen, const Horse* apHorse,
                          const std::optional<RideStart>& aStart, const std::optional<SeatAttempt>& aAttempt,
                          std::optional<ExitProgress> aReplay)
{
    if (aSeen.link != aRecord.link)
        return {LinkStep::Forget, true};

    // The interaction survives new 3D, its controller and graph do not.
    const bool rebuilt = aRecord.installed && aSeen.nodes != aRecord.installed->nodes;
    if (!aRecord.ending && StillRiding(aRecord, apHorse, aStart, aAttempt))
        return {LinkStep::Keep, rebuilt};
    if (aSeen.exitPlaying)
    {
        // Only a revoked copy can lose the stream that would end its exit. Never time out
        // a local transition, a moving replay or a reader of the old installation.
        constexpr uint64_t kStalledExitMs = 3000;
        if (!aReplay)
            return {LinkStep::WaitForExit, rebuilt};
        if (!aRecord.exit || aRecord.exit->tick != aReplay->tick || aReplay->since < aRecord.exit->since)
            return {LinkStep::WaitForExit, rebuilt, false, aReplay};
        if (aReplay->since - aRecord.exit->since < kStalledExitMs)
            return {LinkStep::WaitForExit, rebuilt, false, aRecord.exit};
    }
    // On handback the last PairEnd can still be in the former driver's graph stream.
    const bool handback = aRecord.driverCopy && apHorse && apHorse->body == aRecord.link.horse &&
                          std::holds_alternative<Free>(apHorse->state) &&
                          (!aSeen.slot || aSeen.slot == aRecord.link) &&
                          (!aStart || aStart->press.horse != apHorse->body);
    // A pending reader can delay StopRiding. Preserve the stall interval until the reader releases.
    return {LinkStep::Stop, true, handback, aRecord.exit};
}
} // namespace Coop
