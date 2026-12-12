#pragma once
#include <crime/CrimeTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool ValidAlarm(PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                              const ActorFacts& aVictim, uint64_t aLast);
[[nodiscard]] bool CheckLock(const Offence& aAlarm, uint32_t aCaught);
[[nodiscard]] WitnessDecision Witness(bool aPlayer, bool aNpc, int32_t aLevel);
[[nodiscard]] bool HasGrudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown);
[[nodiscard]] bool IllegalTake(bool aCreated, bool aSameCell, bool aAllowed, bool aOwnerLoaded);
[[nodiscard]] bool Evidence(const StackKey& aItem, ItemId aOwner);
[[nodiscard]] std::optional<Theft> ContainerAlarm(ActorLife aPlayer, const HolderTarget& aHolder, HolderAction aAction,
                                                  ItemId aOwner, const Amount& aMoved);
} // namespace Coop
