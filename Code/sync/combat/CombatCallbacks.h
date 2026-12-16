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
    [[nodiscard]] static bool HasImpact(const Strike& aHit);
    [[nodiscard]] static bool BlockHealing(ActorMode aMode, bool aHeals);
    [[nodiscard]] static DamageStep Damage(const DamageFacts& aFacts);
    [[nodiscard]] static bool UsesPlayerDifficulty(CombatSide aVictim);
    [[nodiscard]] static bool RecordsInjury(CombatSide aAttacker, CombatSide aVictim, float aChange);
    [[nodiscard]] static bool IgnoreAttack(CombatSide aAttacker, CombatSide aVictim, bool aReacting);
    [[nodiscard]] static HitTolerance Tolerance(const ToleranceFacts& aFacts);
    [[nodiscard]] static bool CanStrike(const StrikeTarget& aTarget);
    [[nodiscard]] static bool CanFinishStrike(const StrikeTarget& aTarget);
    [[nodiscard]] static KillNotice Kill(CombatSide aKiller, CombatSide aVictim, bool aSelf);
    [[nodiscard]] static bool Provoked(const Enemy* apEnemy, ActorLife aNpc, CombatSide aSide, CombatSide aOther,
                                       bool aOtherDead, bool aAngered);
    [[nodiscard]] static bool MayRetarget(const Retarget& aFacts, const Enemy* apEnemy);
    [[nodiscard]] static bool NeedsSight(const Candidate& aPlayer);
    [[nodiscard]] static ActorLife Select(const Enemy& aEnemy, ActorLife aCurrent, std::span<const Candidate> aPlayers,
                                          uint64_t aNow);
    [[nodiscard]] static bool BlockCombat(ActorMode aMode, bool aPresenting);
    [[nodiscard]] static bool HoldGroup(size_t aMembers, size_t aCopies);
    [[nodiscard]] static CombatStep Update(ActorMode aMode, bool aSearches);
    [[nodiscard]] static bool RestoreStopped(CombatSide aSide);
    [[nodiscard]] static AttackQuery Attack(CombatSide aOther, uint8_t aFlags, bool aPresenting, bool aProvoked);
    [[nodiscard]] static ActorLife OpeningTarget(const Fight& aFight, std::span<const ActorLife> aPresent);
    [[nodiscard]] static ActorLife GroupToJoin(SubjectId aActor, uint64_t aWanted,
                                               std::span<const GroupHolder> aHolders);
    [[nodiscard]] static GroupStep Group(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget,
                                         bool aActive);
    [[nodiscard]] static GroupWork AfterGroup(bool aGroup);
};
} // namespace Coop
