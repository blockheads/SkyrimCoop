#include <mounts/RideCallTypes.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Passenger.h>
#include <party/rules/Activities.h>

namespace Coop
{
RidePrompt DecideRidePrompt(std::optional<bool> aPlayer, std::optional<bool> aNative)
{
    // A handled player prompt may deliberately hide the action.
    if (aPlayer)
        return *aPlayer ? RidePrompt::Show : RidePrompt::Hide;
    if (!aNative)
        return RidePrompt::ReadNative;
    return *aNative ? RidePrompt::Show : RidePrompt::OfferPassenger;
}

PlayerId HorseWriter(const Horse* apHorse, ActorLife aBody, PlayerId aOwner)
{
    if (apHorse && apHorse->body == aBody)
        if (const auto* ride = std::get_if<Driven>(&apHorse->state))
            return ride->driver.player;
    return aOwner;
}

bool HorseChanged(const Horse* apCurrent, const HorseReport& aReport)
{
    if (!apCurrent || apCurrent->body != aReport.horse)
        return true;
    if (const auto* npc = std::get_if<NpcRide>(&apCurrent->state))
        return aReport.npc != npc->rider;
    return std::holds_alternative<Free>(apCurrent->state) && aReport.npc.has_value();
}

HorseUpdate DecideHorseReport(PlayerId aHost, PlayerId aSender, const Horse* apCurrent, const HorseReport& aReport,
                              ActorFacts aMount, ActorFacts aNpc, bool aNpcRetired)
{
    if (aSender != aHost || aMount.player || !aMount.alive || aMount.body != aReport.horse)
        return {};
    if (apCurrent)
    {
        const auto* old = std::get_if<NpcRide>(&apCurrent->state);
        if (apCurrent->body != aMount.body || (!old && !std::holds_alternative<Free>(apCurrent->state)))
            return {};
        if (old ? aReport.npc == old->rider : !aReport.npc)
            return {HorseStep::Keep};
        if (old && aMount.use == Claim{Role::Ridden, apCurrent->ride})
            aMount.use.reset();
    }
    if (!aReport.npc)
        return {HorseStep::Replace};
    if (aNpcRetired || aReport.npc->actor == SubjectId{} || aReport.npc->life == LifeId{})
        return {};

    // The host can see an NPC riding before it sends that actor's appearance.
    if (aNpc.body == ActorLife{})
        aNpc = {*aReport.npc, aHost, false, true, aNpc.use};
    if (aNpc.player || aNpc.body != *aReport.npc || !CanStartTogether(aMount, aNpc))
        return {};
    return {HorseStep::Replace, aNpc};
}

std::variant<Board, RideRefusal> DecideBoard(const Horse* apHorse, const ActorFacts& aMount, const ActorFacts& aRider,
                                            PlayerId aSender, const RidePress& aPress, const Boarding* apOffer)
{
    if (apHorse && apHorse->ride != aPress.rideSeen)
        return RideRefusal{aPress, RideReason::Changed};
    const RideRefusal unavailable{aPress, RideReason::Unavailable};
    if (!apHorse || apHorse->body != aPress.horse || aMount.body != aPress.horse || aRider.body != aPress.rider ||
        !aRider.player || aRider.owner != aSender || !aMount.alive || !aRider.alive)
        return unavailable;
    if (std::holds_alternative<Free>(apHorse->state))
    {
        auto rider = aRider;
        const bool replace = apOffer && apOffer->player == aSender && apOffer->rider == rider.body &&
                             apOffer->press < aPress.number && rider.use == Claim{Role::Boarding, apOffer->id};
        if (replace)
            rider.use.reset();
        if (!CanStartTogether(aMount, rider))
            return unavailable;
        return replace ? Board::ReplaceOfferAndDrive : Board::Drive;
    }
    const auto* ride = std::get_if<Driven>(&apHorse->state);
    if (!ride || aRider.use || ride->driver.player == aSender || ride->passengers.contains(aSender) ||
        aMount.use != Claim{Role::Ridden, apHorse->ride})
        return unavailable;
    return Board::Join;
}

Resolution ResolveBoarding(PlayerId aSender, const Boarding& aOffer, const Horse& aHorse, const ActorFacts& aRider,
                           const BoardingResult& aResult)
{
    if (aOffer.player != aSender || aResult.id != aOffer.id || aResult.horse != aOffer.horse ||
        aResult.rider != aOffer.rider || aRider.use != Claim{Role::Boarding, aOffer.id})
        return Resolution::Ignore;
    if (aRider.body != aOffer.rider || !aRider.alive || aRider.owner != aSender || aHorse.body != aOffer.horse ||
        aHorse.ride != aOffer.ride || !std::holds_alternative<Driven>(aHorse.state) ||
        aResult.outcome != SeatOutcome::Seated)
        return Resolution::Cancel;
    return Resolution::Confirm;
}

Resolution ResolveStart(PlayerId aSender, const Horse& aHorse, const ActorFacts& aRider, const BoardingResult& aResult)
{
    const auto* start = std::get_if<Starting>(&aHorse.state);
    if (!start || start->driver.player != aSender || start->driver.body != aResult.rider ||
        aHorse.body != aResult.horse || aHorse.ride != aResult.id || aRider.use != Claim{Role::Driving, aResult.id})
        return Resolution::Ignore;
    return aRider.body == aResult.rider && aRider.alive && aResult.outcome == SeatOutcome::Seated ? Resolution::Confirm
                                                                                                  : Resolution::Cancel;
}

bool OfferExpired(const SeatAttempt& aAttempt, uint64_t aNow)
{
    // Give a rebuilding driver the same grace as a stalled exit. Never time out a running 40358.
    constexpr uint64_t kSeatWaitMs = 3000;
    if (aAttempt.phase != OfferPhase::Waiting || !aAttempt.waitingSince)
        return false;
    const auto since = *aAttempt.waitingSince;
    return aNow < since || aNow - since >= kSeatWaitMs;
}

bool CanUseOffer(const Boarding& aOffer, const std::optional<RidePress>& aWaiting, const Horse* apHorse,
                 ActorLife aLocal, const SeatView& aSeen)
{
    return apHorse && aOffer.rider == aLocal && CanApproach(aSeen) &&
           aWaiting == RidePress{aOffer.horse, aOffer.rider, aOffer.ride, aOffer.press} &&
           apHorse->body == aOffer.horse && apHorse->ride == aOffer.ride &&
           std::holds_alternative<Driven>(apHorse->state);
}

bool CanApproach(const SeatView& aSeen)
{
    return !aSeen.link && !aSeen.mounted && !aSeen.gettingOnOff && !aSeen.riderPairClip;
}

bool CanBeginRide(const Horse* apHorse, ActorLife aHorse, ActorLife aLocal, ActorLife aRider)
{
    return aLocal == aRider && apHorse && apHorse->body == aHorse && std::holds_alternative<Free>(apHorse->state);
}

bool CanAdoptRide(WorldId aWorld, ActorLife aLocal, ActorLife aHorse, const SeatView& aSeen)
{
    return aSeen.nodes && MatchesNodes(aWorld, aLocal, aHorse, *aSeen.nodes) && aSeen.mounted && !aSeen.link &&
           aSeen.slot && aSeen.slot->world == aWorld && aSeen.slot->rider == aLocal && aSeen.slot->horse == aHorse &&
           !aSeen.slot->press && aSeen.slot->action == ActionId{} &&
           aSeen.sitState == 3 && aSeen.seatedPose && !aSeen.pending && !aSeen.gettingOnOff && !aSeen.riderPairClip;
}

bool CanBoardRide(const Horse* apHorse, ActorLife aHorse, ActorLife aDriver, PlayerId aPlayer, ActorLife aLocal)
{
    if (!apHorse || apHorse->body != aHorse)
        return false;
    const auto* ride = std::get_if<Driven>(&apHorse->state);
    return ride && ride->driver.body == aDriver && ride->driver.body != aLocal && ride->driver.player != aPlayer &&
           !ride->passengers.contains(aPlayer);
}

bool RideStarted(WorldId aWorld, const RidePress& aPress, bool aStarted, const std::optional<Interaction>& aLink)
{
    // A low-process start can return false after installing the requested interaction.
    return aStarted || (aLink && aLink->world == aWorld && MatchesStart(aPress, *aLink));
}

bool MatchesStart(const RidePress& aPress, const Interaction& aLink)
{
    return aLink.press == aPress.number && aLink.horse == aPress.horse && aLink.rider == aPress.rider;
}
} // namespace Coop
