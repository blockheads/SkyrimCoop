#pragma once
#include <Values/CharacterSheet.h>
#include <crime/CrimeTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool ValidAlarm(PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                              const ActorFacts& aVictim, uint64_t aLast);
[[nodiscard]] bool CheckLock(const Offence& aAlarm, const LockRoll& aLast);
[[nodiscard]] PendingWitness JudgeWitness(bool aPlayer, bool aNpc, int32_t aLevel, ActorLife aDoer = {});
[[nodiscard]] Accusation DecideViolence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim);
[[nodiscard]] WarningTarget Warned(bool aPlayerSlot, bool aThief, bool aDeparted);
[[nodiscard]] bool HasGrudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown);
[[nodiscard]] std::optional<TheftTarget> LooseAlarm(TheftTarget aItem, bool aCreated, bool aSameCell, uint32_t aKeeper);
[[nodiscard]] SkillUpdates SentenceLoss(const CharacterSheet& aSheet, uint32_t aLosses);
[[nodiscard]] bool EvidenceTarget(HolderId aTarget, const ActorFacts& aCurrent);
[[nodiscard]] bool Evidence(const StackKey& aItem, ItemId aOwner);
[[nodiscard]] std::optional<Theft> ContainerAlarm(ActorLife aPlayer, const HolderTarget& aHolder, HolderAction aAction,
                                                  ItemId aOwner, const Amount& aMoved);
} // namespace Coop
