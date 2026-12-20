#include <algorithm>
#include <cmath>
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

bool StartsLanding(const RideLink& aRecord, ActorLife aLocal)
{
    // A driver's own link has no action: its exit clip ends the riding pose.
    return aRecord.phase == LinkPhase::Linked && aRecord.link.rider == aLocal && aRecord.link.action != ActionId{};
}

bool DropsThroughHorse(const RideLink& aRecord, ActorLife aLocal)
{
    return aRecord.link.rider != aLocal || aRecord.link.action != ActionId{};
}

namespace
{
// Standing up lifts the pelvis about 85 units over where it sat, and the seat is about 130 over the horse's feet.
constexpr float kOffTheSeat = 90;
constexpr uint64_t kLandingRestMs = 1000, kLandingLongestMs = 15000;
} // namespace

PassengerLanding FollowLanding(PassengerLanding aLanding, float aHeight, uint64_t aNow)
{
    if (!aLanding.from)
    {
        aLanding.from = aLanding.height = aHeight;
        aLanding.stillSince = aLanding.detachedAt;
    }
    else if (std::abs(aHeight - aLanding.height) > 1.f)
    {
        aLanding.height = aHeight;
        aLanding.stillSince = aNow;
    }
    return aLanding;
}

LandingStep DecideLanding(const PassengerLanding& aLanding, const SeatView& aSeen, uint64_t aNow)
{
    if (aNow < aLanding.detachedAt || !aSeen.seatedPose || aSeen.mounted || aSeen.sitState != 0 ||
        aSeen.pending || aSeen.gettingOnOff || aSeen.riderPairClip || aSeen.lying)
        return LandingStep::Done;
    // The controller reports ground on the horse's back too, while the rider slides off it. Standing up there lifts
    // it over its seat. Stand only what has come down or come to rest (a ledge), and give JumpFall time first.
    const auto elapsed = aNow - aLanding.detachedAt;
    const bool still = aNow - std::max(aLanding.stillSince, aLanding.detachedAt) >= kLandingRestMs;
    const bool down = aLanding.from && *aLanding.from - aSeen.height >= kOffTheSeat;
    if (elapsed >= kLandingLongestMs || (elapsed >= 3000 && still))
        return LandingStep::Done;
    if (elapsed >= 1000 && (aSeen.swimming || (aSeen.grounded && (down || still))))
        return LandingStep::Stand;
    return LandingStep::Wait;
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
    const bool seated = Installed(aSeen) || (aSeen.soloSeat && aSeen.seatedPose && aSeen.slot == aSeen.link);
    if (aStart.link && aStart.link == aSeen.link && aSeen.sitState == 3 && seated)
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
constexpr uint64_t kStalledExitMs = 3000;

bool SeatedPassenger(const SeatView& aSeen, const Horse* apHorse)
{
    return aSeen.quickStarted && aSeen.link && aSeen.nodes && aSeen.sitState == 3 && aSeen.seatedPose &&
           !aSeen.pending && !aSeen.riderPairClip && apHorse && apHorse->body == aSeen.link->horse;
}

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

bool CanEndHorsePair(const RideLink& aRecord, const SeatView& aSeen, const Horse* apHorse,
                     const std::optional<RideStart>& aStart, bool aClosing)
{
    const auto& link = aRecord.link;
    if (!aRecord.driverCopy || aRecord.phase == LinkPhase::Ending || !apHorse || apHorse->body != link.horse ||
        (aSeen.slot && aSeen.slot != link) || (aStart && aStart->press.horse == link.horse))
        return false;
    // The rider's own exit can clear both handles before the horse gets PairEnd.
    if (aSeen.link != link && (aSeen.link || aSeen.mounted || aSeen.slot || aSeen.pending))
        return false;
    // The former driver's stream may still own PairEnd. Closing can also precede the handback.
    if (std::holds_alternative<Free>(apHorse->state))
        return true;
    const auto* ride = std::get_if<Driven>(&apHorse->state);
    return aClosing && ride && ride->driver.body == link.rider && apHorse->ride == aRecord.action;
}

LinkCleanup DecideCleanup(const RideLink& aRecord, const SeatView& aSeen, const Horse* apHorse,
                          const std::optional<RideStart>& aStart, const std::optional<SeatAttempt>& aAttempt,
                          std::optional<ExitProgress> aReplay)
{
    const bool linked = aSeen.link == aRecord.link;
    const bool detached = !aSeen.link && !aSeen.mounted;
    // Skyrim can detach the copy before this observation. Remember that exit until
    // the seat is revoked, otherwise the last standing pose would make us reattach it.
    if (aRecord.phase == LinkPhase::Linked && (linked || detached) && aReplay && aSeen.Exiting() && !aSeen.pending)
        return {LinkStep::LeaveSaddle, true};

    const bool onFoot = aRecord.phase == LinkPhase::OnFoot;
    if (!linked && !(onFoot && detached))
        return {LinkStep::Forget, true, CanEndHorsePair(aRecord, aSeen, apHorse, aStart, false)};

    // The interaction survives new 3D, its controller and graph do not.
    const bool rebuilt = aRecord.installed && aSeen.nodes != aRecord.installed->nodes;
    if (aRecord.phase != LinkPhase::Ending && StillRiding(aRecord, apHorse, aStart, aAttempt))
        return {LinkStep::Keep, rebuilt};
    if (aRecord.phase == LinkPhase::Linked && SeatedPassenger(aSeen, apHorse))
    {
        // A remote driver's exit can still have the horse's collision off after the flags clear.
        // Let that exit restore it before finishing the passenger on top of the horse.
        const auto wait = aRecord.exit.value_or(ExitProgress{aSeen.tick});
        const bool stalled = aSeen.tick < wait.since || aSeen.tick - wait.since >= kStalledExitMs;
        // A reader can still delay the finish. Keep the original deadline through retries.
        if (!aSeen.gettingOnOff && !aSeen.horseChanging && (aSeen.horseCollides || stalled))
            return {LinkStep::LeaveSaddle, true, false, wait};
        if (!stalled)
            return {LinkStep::WaitForExit, rebuilt, false, wait};
    }
    if (aSeen.Exiting() && aSeen.riderPairClip)
    {
        // Only a revoked copy can lose the stream that would end its exit. Never time out
        // a local transition, a moving replay or a reader of the old installation.
        if (!aReplay)
            return {LinkStep::WaitForExit, rebuilt};
        if (!aRecord.exit || aRecord.exit->tick != aReplay->tick || aReplay->since < aRecord.exit->since)
            return {LinkStep::WaitForExit, rebuilt, false, aReplay};
        if (aReplay->since - aRecord.exit->since < kStalledExitMs)
            return {LinkStep::WaitForExit, rebuilt, false, aRecord.exit};
    }
    // A pending reader can delay StopRiding. Preserve the stall interval until the reader releases.
    return {onFoot ? LinkStep::Forget : LinkStep::Stop, true,
            CanEndHorsePair(aRecord, aSeen, apHorse, aStart, false), aRecord.exit};
}
} // namespace Coop
