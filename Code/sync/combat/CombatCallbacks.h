#pragma once
#include <combat/CombatTypes.h>

namespace Coop
{
// Engine jobs retain this world's inbox until the original call returns.
struct CombatCallbacks
{
    virtual ~CombatCallbacks() = default;
    virtual void Stopped(ActorLife aCopy) = 0;
    virtual void Killed(KillCredit aCredit) = 0;
    virtual void Landed(Strike aStrike) = 0;
    virtual void LostHealth(ActorLife aNpc, ActorLife aPlayer, float aDamage) = 0;
    [[nodiscard]] static bool RideTogether(CombatSide aFirst, CombatSide aSecond, uint32_t aFirstMount,
                                           uint32_t aSecondMount);
    [[nodiscard]] static bool AttackCredit(CombatSide aAttacker, CombatSide aVictim);
    [[nodiscard]] static bool PlayerFinisher(CombatSide aAttacker, CombatSide aVictim, bool aDead);
    [[nodiscard]] static HitRoute Route(CombatSide aAttacker, CombatSide aVictim, bool aTogether,
                                        bool aReflection = false);
    [[nodiscard]] static ActorLife Select(const Enemy& aEnemy, ActorLife aCurrent, ActorLife aSkyrim,
                                          std::span<const Candidate> aPlayers, uint64_t aNow);
    [[nodiscard]] static GroupStep Group(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget,
                                         bool aActive);
};
} // namespace Coop
