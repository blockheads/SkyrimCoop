#include <party/rules/Delivery.h>

namespace Coop
{
StoryGrantStep PlanGrant(const Gift& aGift, size_t aHistory, bool aPlaying, uint64_t aAccount, bool aReader)
{
    if (aHistory >= 1000000 || !aPlaying || !ValidGift(aGift))
        return StoryGrantStep::Reject;
    if (!aGift.change)
        return StoryGrantStep::CalculateCredits;
    // The world call has already run on the host. Only its resulting sheet may need reading.
    return aReader && aAccount ? StoryGrantStep::RecordAndRead : StoryGrantStep::Record;
}

ItemCredit CreditReward(uint64_t aCursor, size_t aIndex, bool aVisitor, int32_t aAmount, bool aDress)
{
    if (aCursor != aIndex)
        return {};
    if (aVisitor)
        return {aAmount ? RewardCreditStep::Project : RewardCreditStep::Advance, aAmount};
    return {aAmount || aDress ? RewardCreditStep::Apply : RewardCreditStep::Advance, aAmount};
}

RewardCreditStep NextItemCredit(std::span<const Gift> aHistory, uint64_t aCursor, unsigned aDelivered)
{
    if (aDelivered >= 32 || aCursor >= aHistory.size())
        return RewardCreditStep::Wait;
    return aHistory[aCursor].change ? RewardCreditStep::Offer : RewardCreditStep::ReadBag;
}

ItemCredit PriceItemCredit(const Gift& aGift, const Bag& aBag)
{
    const auto count = RewardBalance(aBag, aGift);
    const auto next = RewardCount(count, aGift);
    if (!next)
        return {};
    const auto amount = *next - count;
    return {amount || aGift.dress ? RewardCreditStep::Apply : RewardCreditStep::Advance, amount};
}

std::optional<RewardOffer> PlanRewardOffer(std::span<const Gift> aHistory, uint64_t aIndex, uint64_t aArrival,
                                           std::optional<ActorLife> aSent, ActorLife aBody)
{
    if (aSent == aBody)
        return {};
    return RewardOffer{RewardEnd(aHistory, aIndex), aArrival};
}

RewardReceipt DecideReceipt(uint64_t aThrough, uint64_t aReceived, std::optional<uint64_t> aInFlight)
{
    if (!aThrough)
        return aInFlight ? RewardReceipt::Reject : RewardReceipt::Accept;
    if (!aInFlight || !AcceptReward(aThrough, aReceived, *aInFlight))
        return RewardReceipt::Reject;
    return aThrough == *aInFlight ? RewardReceipt::Close : RewardReceipt::Accept;
}

bool RequestRepair(PlayerId aLocal, PlayerId aPlayer, std::optional<uint64_t> aLast, uint64_t aNow)
{
    return aPlayer != aLocal && CanRequestSheet(aNow, aLast);
}

bool StartRepair(CharacterId aLocal, CharacterId aCharacter, ActorLife aBody, const ScriptCheckpoint* apScripts)
{
    return apScripts && aCharacter == aLocal && apScripts->requested != aBody;
}

AwardQueue QueueAward(CharacterId aLocal, CharacterId aTarget, const StoryReward& aReward, uint64_t aThrough,
                      uint64_t aLast)
{
    if (aTarget != aLocal || aTarget == CharacterId{} || !ValidAward(aReward))
        return AwardQueue::Ignore;
    if (!aThrough)
        return AwardQueue::Personal;
    return aThrough > aLast ? AwardQueue::Pending : AwardQueue::Ignore;
}

RewardCheckpoint DecideCheckpoint(bool aPending, CharacterId aLocal, CharacterId aReport,
                                  std::optional<ActorLife> aRequested, ActorLife aBody, bool aWaiting)
{
    if (aPending)
        return {};
    const bool current = aReport == aLocal;
    return {true, current && aRequested == aBody, current && aWaiting, true};
}

RewardFrame PlanRewardFrame(bool aInput, bool aPersonal, std::optional<uint64_t> aPending, uint64_t aFinished,
                            bool aWaiting, std::optional<ActorLife> aReported, ActorLife aLocal, uint64_t aRetry,
                            uint64_t aNow)
{
    if (!aInput)
        return {};
    if (aNow < aRetry)
        return {aPersonal};
    if (aPending)
        return {aPersonal, *aPending == aFinished ? RewardWork::Verify : RewardWork::Apply};
    // Report the new life without repeating a gain already applied to this character.
    if (aFinished && !aWaiting && aReported != aLocal)
        return {aPersonal, RewardWork::Resample};
    return {aPersonal};
}

PersonalStep PlanPersonal(ActorLife aPicker, ActorLife aLocal, uint64_t aRetry, uint64_t aNow)
{
    if (aNow < aRetry)
        return PersonalStep::Wait;
    return aPicker == aLocal ? PersonalStep::Apply : PersonalStep::Discard;
}

SheetRead AfterAward(const StoryReward& aReward, bool aCompleted, size_t aRemaining)
{
    if (aCompleted && IsRevocation(aReward))
        return SheetRead::CheckRemoval;
    return aRemaining == 1 ? SheetRead::Final : SheetRead::Skip;
}

bool ObserveHostReward(bool aChanged, bool aObserved, uint64_t aRetry, uint64_t aNow)
{
    return aChanged && !aObserved && aNow >= aRetry;
}

RewardOutcome HostSheet(bool aRead, RewardRetry aRetry, uint64_t aNow)
{
    if (aRead)
        return {RewardStep::Advance};
    if (aRetry.Retry(aNow))
        return {RewardStep::Retry, aRetry};
    // The host character remains in the native save. Release the publication gate.
    return {RewardStep::Advance, {}, RewardProblem::HostUnreadable};
}

RewardOutcome RewardApplied(bool aQueued, bool aPersonal, RewardRetry aRetry, uint64_t aNow)
{
    if (aQueued)
        return {aPersonal ? RewardStep::Advance : RewardStep::Await};
    if (aRetry.Retry(aNow))
        return {RewardStep::Retry, aRetry};
    return {RewardStep::Advance, {}, RewardProblem::Refused};
}

RewardOutcome RewardCompletion(bool aDone, uint64_t aStarted, uint64_t aNow)
{
    if (aDone)
        return {RewardStep::Advance};
    if (AwaitReward(aStarted, aNow))
        return {RewardStep::Await};
    return {RewardStep::Advance, {}, RewardProblem::NoCompletion};
}

RewardOutcome ReadAfterAward(SheetRead aRead, const StoryReward& aReward, const CharacterSheet* apSheet,
                             RewardRetry aRetry, uint64_t aNow)
{
    if (aRead == SheetRead::Skip ||
        (apSheet && (aRead != SheetRead::CheckRemoval || !RevocationPending(aReward, *apSheet))))
        return {RewardStep::Advance};
    if (aRetry.Retry(aNow))
        return {RewardStep::Retry, aRetry};
    if (!apSheet)
        return {RewardStep::Defer, {}, RewardProblem::Unreadable};
    return {RewardStep::Advance, {}, RewardProblem::StillPresent};
}

GrantDestination DirectGrant(PlayerId aOnly, ActorLife aPicker, std::optional<ActorLife> aCurrent)
{
    if (aOnly == PlayerId{})
        return GrantDestination::Party;
    return aPicker == aCurrent ? GrantDestination::Personal : GrantDestination::Discard;
}
} // namespace Coop
