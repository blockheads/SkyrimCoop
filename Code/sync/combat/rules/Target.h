#pragma once
#include <combat/CombatTypes.h>

namespace Coop
{
[[nodiscard]] bool PursuesPlayers(const Enemy& aEnemy, bool aFighting, bool aTargetsPlayer, bool aEmpty,
                                   uint64_t aNow);
[[nodiscard]] bool KeepInjury(uint64_t aTick, uint64_t aNow, bool aFighting);
void Hurt(Enemy& aEnemy, ActorLife aPlayer, float aDamage, uint64_t aNow);
// aSkyrim: the player Skyrim picked (47191). It stands when no player qualifies, unless that player is hidden.
[[nodiscard]] ActorLife ChooseTarget(const Enemy& aEnemy, ActorLife aCurrent, ActorLife aSkyrim,
                                     std::span<const Candidate> aPlayers, uint64_t aNow);
} // namespace Coop
