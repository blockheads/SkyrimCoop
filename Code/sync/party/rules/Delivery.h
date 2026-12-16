#pragma once
#include <party/RewardTypes.h>
#include <party/rules/Rewards.h>

namespace Coop
{
enum class StoryGrantStep : uint8_t
{
    Reject,
    Record,
    RecordAndRead,
    CalculateCredits
};
[[nodiscard]] StoryGrantStep PlanGrant(const Gift& aGift, size_t aHistory, bool aPlaying, uint64_t aAccount,
                                       bool aReader);

enum class RewardCreditStep : uint8_t
{
    Wait,
    Advance,
    Project,
    Apply,
    ReadBag,
    Offer
};
struct ItemCredit
{
    RewardCreditStep step{};
    int32_t amount{};
};
[[nodiscard]] ItemCredit CreditReward(uint64_t aCursor, size_t aIndex, bool aVisitor, int32_t aAmount, bool aDress);
[[nodiscard]] RewardCreditStep NextItemCredit(std::span<const Gift> aHistory, uint64_t aCursor, unsigned aDelivered);
[[nodiscard]] ItemCredit PriceItemCredit(const Gift& aGift, const Bag& aBag);

struct RewardOffer
{
    uint64_t end{};
    uint64_t quietThrough{};
    [[nodiscard]] bool Quiet(uint64_t aIndex) const
    {
        return aIndex < quietThrough;
    }
};
[[nodiscard]] std::optional<RewardOffer> PlanRewardOffer(std::span<const Gift> aHistory, uint64_t aIndex,
                                                         uint64_t aArrival, std::optional<ActorLife> aSent,
                                                         ActorLife aBody);
enum class RewardReceipt : uint8_t
{
    Reject,
    Accept,
    Close
};
[[nodiscard]] RewardReceipt DecideReceipt(uint64_t aThrough, uint64_t aReceived, std::optional<uint64_t> aInFlight);
[[nodiscard]] bool RequestRepair(PlayerId aLocal, PlayerId aPlayer, std::optional<uint64_t> aLast, uint64_t aNow);
[[nodiscard]] bool StartRepair(CharacterId aLocal, CharacterId aCharacter, ActorLife aBody,
                               const ScriptCheckpoint* apScripts);
enum class AwardQueue : uint8_t
{
    Ignore,
    Personal,
    Pending
};
[[nodiscard]] AwardQueue QueueAward(CharacterId aLocal, CharacterId aTarget, const StoryReward& aReward,
                                    uint64_t aThrough, uint64_t aLast);

struct RewardCheckpoint
{
    bool allow{};
    bool clearRepair{};
    bool mark{};
    bool supersedeFields{};
};
[[nodiscard]] RewardCheckpoint DecideCheckpoint(bool aPending, CharacterId aLocal, CharacterId aReport,
                                                std::optional<ActorLife> aRequested, ActorLife aBody, bool aWaiting);

enum class RewardWork : uint8_t
{
    Idle,
    Apply,
    Verify,
    Resample
};
struct RewardFrame
{
    bool personal{};
    RewardWork work{};
    [[nodiscard]] bool NeedsPort() const
    {
        return personal || work != RewardWork::Idle;
    }
};
[[nodiscard]] RewardFrame PlanRewardFrame(bool aInput, bool aPersonal, std::optional<uint64_t> aPending,
                                          uint64_t aFinished, bool aWaiting, std::optional<ActorLife> aReported,
                                          ActorLife aLocal, uint64_t aRetry, uint64_t aNow);
enum class PersonalStep : uint8_t
{
    Wait,
    Discard,
    Apply
};
[[nodiscard]] PersonalStep PlanPersonal(ActorLife aPicker, ActorLife aLocal, uint64_t aRetry, uint64_t aNow);
enum class SheetRead : uint8_t
{
    Skip,
    CheckRemoval,
    Final
};
[[nodiscard]] SheetRead AfterAward(const StoryReward& aReward, bool aCompleted, size_t aRemaining);
enum class RewardStep : uint8_t
{
    Retry,
    Await,
    Advance,
    Defer
};
struct RewardOutcome
{
    RewardStep step{};
    RewardRetry retry{};
    std::optional<RewardProblem> warning;
};
[[nodiscard]] bool ObserveHostReward(bool aChanged, bool aObserved, uint64_t aRetry, uint64_t aNow);
[[nodiscard]] RewardOutcome HostSheet(bool aRead, RewardRetry aRetry, uint64_t aNow);
[[nodiscard]] RewardOutcome RewardApplied(bool aQueued, bool aPersonal, RewardRetry aRetry, uint64_t aNow);
[[nodiscard]] RewardOutcome RewardCompletion(bool aDone, uint64_t aStarted, uint64_t aNow);
[[nodiscard]] RewardOutcome ReadAfterAward(SheetRead aRead, const StoryReward& aReward, const CharacterSheet* apSheet,
                                           RewardRetry aRetry, uint64_t aNow);
enum class GrantDestination : uint8_t
{
    Discard,
    Party,
    Personal
};
[[nodiscard]] GrantDestination DirectGrant(PlayerId aOnly, ActorLife aPicker, std::optional<ActorLife> aCurrent);
} // namespace Coop
