#pragma once
#include <combat/CombatTypes.h>

namespace Coop
{
void Hurt(Enemy& aEnemy, ActorLife aPlayer, float aDamage, uint64_t aNow);
[[nodiscard]] ActorLife ChooseTarget(const Enemy& aEnemy, ActorLife aCurrent, std::span<const Candidate> aPlayers,
                                     uint64_t aNow);
} // namespace Coop
