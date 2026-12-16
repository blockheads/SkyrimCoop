#pragma once
#include <combat/CombatTypes.h>

namespace Coop
{
[[nodiscard]] bool PursuesPlayers(const Enemy& aEnemy, bool aFighting, bool aTargetsPlayer, bool aEmpty,
                                   uint64_t aNow);
[[nodiscard]] bool KeepInjury(uint64_t aTick, uint64_t aNow, bool aFighting);
void Hurt(Enemy& aEnemy, ActorLife aPlayer, float aDamage, uint64_t aNow);

[[nodiscard]] bool KeepPardon(const CopyView& aView, ActorLife aFighter, const Fight* apFight);
[[nodiscard]] bool CountsInjury(const CopyView& aView, const Strike& aHit);
[[nodiscard]] bool BecomesEnemy(const CopyView& aView, const Fight& aFight, bool aPardoned);
[[nodiscard]] Enemy RefreshEnemy(const CopyView& aView, const Enemy& aEnemy, const Fight* apFight, uint64_t aNow);
[[nodiscard]] bool ForgetEnemy(const Enemy& aEnemy);
[[nodiscard]] Enemy AngerEnemy(const Enemy* apEnemy, const Strike& aHit, uint64_t aNow);
[[nodiscard]] bool Provoked(const Enemy* apEnemy, ActorLife aNpc, CombatSide aSide, CombatSide aOther, bool aOtherDead,
                            bool aAngered);

[[nodiscard]] bool MayRetarget(const Retarget& aFacts, const Enemy* apEnemy);
[[nodiscard]] bool NeedsSight(const Candidate& aPlayer);
[[nodiscard]] ActorLife ChooseTarget(const Enemy& aEnemy, ActorLife aCurrent, std::span<const Candidate> aPlayers,
                                     uint64_t aNow);
} // namespace Coop
