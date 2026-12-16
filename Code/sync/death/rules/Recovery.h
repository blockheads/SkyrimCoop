#pragma once
#include <death/DeathTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] RecoveryClock AdvanceRecovery(RecoveryClock aClock, uint64_t aNow, bool aFighting, bool aPaused);
[[nodiscard]] PlayerId ChooseSurvivor(PlayerId aHost, const std::optional<Destination>& aFrom,
                                       std::span<const Survivor> aChoices);
[[nodiscard]] Recovery DescribeRecovery(ActorLife aBody, const RecoveryClock& aClock, bool aCombat, bool aWiped);
[[nodiscard]] RecoveryStep DecideRecovery(const Recovery& aStatus, const PartyLife& aPlayer,
                                           std::span<const Survivor> aStanding, bool aPaused);
[[nodiscard]] std::optional<ActorLife> NextLife(ActorLife aBody);
} // namespace Coop
