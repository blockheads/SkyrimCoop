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
// A return that landed already stands on its owner's game (Deaths::Landed).
[[nodiscard]] bool StandsUp(const PartyLife& aMember);
// Everyone down is a wipe until the world is replaced, unless a landed return stands up.
[[nodiscard]] bool DecideWiped(bool aWiped, std::span<const PartyLife> aParty);
} // namespace Coop
