#pragma once
#include <combat/CombatTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool FellowRiders(CombatSide aFirst, CombatSide aSecond, uint32_t aFirstMount, uint32_t aSecondMount);
[[nodiscard]] bool AttackCredit(CombatSide aAttacker, CombatSide aVictim);
[[nodiscard]] bool PlayerFinisher(CombatSide aAttacker, CombatSide aVictim, bool aDead);
[[nodiscard]] HitRoute JudgeHit(CombatSide aAttacker, CombatSide aVictim, bool aTogether, bool aReflection = false);
[[nodiscard]] bool HasImpact(const Strike& aHit);
[[nodiscard]] bool BlockHealing(ActorMode aMode, bool aHeals);
[[nodiscard]] DamageStep JudgeDamage(const DamageFacts& aFacts);
[[nodiscard]] bool UsesPlayerDifficulty(CombatSide aVictim);
[[nodiscard]] bool RecordsInjury(CombatSide aAttacker, CombatSide aVictim, float aChange);
[[nodiscard]] bool IgnoreAttack(CombatSide aAttacker, CombatSide aVictim, bool aReacting);
[[nodiscard]] HitTolerance JudgeTolerance(const ToleranceFacts& aFacts);
[[nodiscard]] bool CanStrike(const StrikeTarget& aTarget);
[[nodiscard]] bool CanFinishStrike(const StrikeTarget& aTarget);

struct StrikeReceipt
{
    bool spend{};
    bool deliver{};
};
[[nodiscard]] StrikeReceipt ReceiveStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast,
                                          const ActorFacts& aAttacker, const ActorFacts& aVictim, ActionId aRide,
                                          ActionId aOtherRide);
[[nodiscard]] bool AcceptStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast, const ActorFacts& aAttacker,
                                const ActorFacts& aVictim, ActionId aRide = {}, ActionId aOtherRide = {});
[[nodiscard]] HitReaction React(FriendlyHits& aHits, uint64_t aNow, std::optional<int32_t> aAllowed);

// The attacker's game.
struct StrikeRelay
{
    bool send{};
    std::optional<HealthMeter> meter;
};
enum class MeterStep : uint8_t
{
    Wait,
    Show,
    ShowLast,
    Drop
};
[[nodiscard]] StrikeRelay RelayStrike(const CopyView& aView, const Strike& aHit, bool aPlaying, uint64_t aNow);
[[nodiscard]] MeterStep StepMeter(const CopyView& aView, const HealthMeter& aMeter, uint64_t aNow);

// The victim's game.
enum class DeliveryStep : uint8_t
{
    Drop,
    Expire,
    Wait,
    Apply
};
struct DeliveryPlan
{
    DeliveryStep step{};
    uint64_t until{};
    bool provoke{};
};
enum class ReactionRecord : uint8_t
{
    Keep,
    Count,
    Anger
};
[[nodiscard]] DeliveryPlan PlanDelivery(const CopyView& aView, const Strike& aHit, uint64_t aUntil, bool aWaiting,
                                        uint64_t aNow);
[[nodiscard]] ReactionRecord RecordReaction(HitResult aResult, HitReaction aReaction, const FriendlyHits& aHits);
[[nodiscard]] bool ForgetHits(const FriendlyHits& aHits, uint64_t aNow);
} // namespace Coop
