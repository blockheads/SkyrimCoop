#pragma once
#include <combat/CombatTypes.h>

namespace Coop
{
using LifeKey = std::pair<SubjectId, LifeId>;
using CreditedLives = std::set<LifeKey>;

[[nodiscard]] KillNotice JudgeKill(CombatSide aKiller, CombatSide aVictim, bool aSelf);
// A victim pays once. A paired death has its own reward.
[[nodiscard]] bool OwesReward(const CreditedLives& aCredited, const KillCredit& aCredit);
[[nodiscard]] bool PaidByPair(const KillCredit& aPending, ActorLife aPairVictim);

[[nodiscard]] bool AcceptKill(const CopyView& aView, const KillCredit& aKill);
enum class CreditStep : uint8_t
{
    Wait,
    Drop,
    Expire,
    Publish
};
[[nodiscard]] CreditStep ConfirmKill(const CopyView& aView, const CreditedLives& aCredited, const KillCredit& aKill,
                                     uint64_t aUntil, uint64_t aNow);

enum class FallStep : uint8_t
{
    Wait,
    Drop,
    Expire,
    Fall,
    Award
};
struct FallPlan
{
    FallStep step{};
    uint64_t until{};
    std::optional<ActorLife> killer; // Absent when this game awards its own player afterwards.
    bool award{};
};
[[nodiscard]] FallPlan PlanFall(const CopyView& aView, const KillCredit& aKill, uint64_t aUntil, bool aFell,
                                uint64_t aNow);
} // namespace Coop
