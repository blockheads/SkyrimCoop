#include <travel/rules/Moves.h>

namespace Coop
{
QueuedStep DecideQueued(const TravelWork& aWork, const Landing* apNext)
{
    if (aWork.move || aWork.departing || aWork.held || aWork.completed || !apNext)
        return QueuedStep::Wait;
    return apNext->story ? QueuedStep::Story : QueuedStep::Move;
}

LegStep DecideLeg(const Journey& aTrip, OrderStep aStep, const Landing* apMove, bool aQueued)
{
    // A settled vision and its return are two moves. Competing doors still supersede one another.
    if (aTrip.order != TravelOrder::Story)
        return LegStep::Supersede;
    const bool busy = aQueued || (apMove && !AwaitingLeader(apMove->journey.order));
    return aStep == OrderStep::Follow && busy ? LegStep::Queue : LegStep::Continue;
}

bool AnswersHeldMove(const Journey& aTrip, PlayerId aLocal, uint64_t aHeld)
{
    return aHeld && aTrip.leader == aLocal && aTrip.number == aHeld;
}

bool TravelSignal::CarryMount(bool aDead, bool aSameInteraction, bool aRidden) const
{
    return bringHorse && !aDead && aSameInteraction && aRidden;
}

TravelSignal DescribeDeparture(const Journey& aTrip, bool aLeader)
{
    return {.trip = aTrip.trip,
            .target = aTrip.target,
            .fast = aTrip.fast,
            .leading = aLeader,
            .grid = GridCell(aTrip.target.place).value_or(TravelCell{}),
            .personal = aTrip.order == TravelOrder::Recall,
            .alreadyThere = aLeader && aTrip.order == TravelOrder::Settle,
            // 40445 carries the native leader's horse. A MoveTo follower has to bring its own.
            .bringHorse = !aLeader};
}

LocalDeparture DecideLocalDeparture(const QueuedMove& aMove, bool aStory, const std::optional<Destination>& aTarget)
{
    if (!aTarget || !ValidDestination(*aTarget))
        return {aMove.marker ? DepartStep::RefuseMap : DepartStep::RunScript};
    if (aStory)
        return {DepartStep::Ask, TravelEvent::Story};
    if (aMove.marker)
        return {DepartStep::Ask, TravelEvent::Fast};
    return {DepartStep::Ask, aMove.door ? TravelEvent::Door : TravelEvent::Depart};
}

CompletionStep DecideCompletion(const TravelPass& aPass, const Landing* apMove)
{
    if (aPass.following)
        return apMove && apMove->issued == aPass.number && apMove->journey.trip == aPass.trip ? CompletionStep::Follower
                                                                                              : CompletionStep::Ignore;
    if (aPass.forced)
        return CompletionStep::Forced;
    return aPass.trip == ActionId{} ? CompletionStep::Here : CompletionStep::Arrived;
}

AttemptDecision DecideAttempt(const Landing& aMove, const MoveAttempt& aAttempt, uint64_t aNow)
{
    const auto order = aMove.journey.order;
    if (aAttempt.queued)
    {
        if (order == TravelOrder::Deed)
            return {AttemptStep::Own};
        return {AttemptStep::Follow, aMove.attempts > 1 ? aNow + 5000 : 0};
    }
    if (aAttempt.unavailable && (order == TravelOrder::Deed || (aMove.story && order == TravelOrder::Settle)))
        return {AttemptStep::Missing};
    // A superseded move clears its native slot next frame. Repeated failures can mean a missing cell.
    return {AttemptStep::Retry, aNow + (aMove.attempts == 1 ? 100 : 5000)};
}

AlignmentDecision DecideAlignment(const Landing& aMove, bool aAligned, const std::optional<Destination>& aHere,
                                  uint64_t aNow)
{
    if (!aAligned)
        return {AlignStep::Retry, aNow + 100, 0};
    if (!aHere)
        return {AlignStep::Wait, aMove.retry, aMove.attempts};
    const auto step = AwaitingLeader(aMove.journey.order) ? AlignStep::Stay : AlignStep::Report;
    return {step, aMove.retry, aMove.attempts};
}

bool CanGather(bool aWanted, uint64_t aHeld, bool aQueued)
{
    return aWanted && !aHeld && !aQueued;
}

bool CanFollow(const TravelWork& aWork)
{
    // A slow loading screen cannot release a held door before the reliable host order.
    return aWork.move && !aWork.held && !aWork.completed;
}

TravelBlock ExplainDenial(const std::optional<TravelConditions>& aConditions)
{
    const auto block = CheckTravel(aConditions);
    return block == TravelBlock::None ? TravelBlock::Busy : block;
}

MovedStep DecideMoved(const TravelPass& aReport, const TravelPass* apHeld)
{
    if (!aReport.number)
        return MovedStep::Forced;
    return apHeld && aReport.number == apHeld->number && apHeld->step == TravelGateStep::Run ? MovedStep::Arrived
                                                                                             : MovedStep::Ignore;
}
} // namespace Coop
