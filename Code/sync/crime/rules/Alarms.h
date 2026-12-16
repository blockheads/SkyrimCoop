#pragma once
#include <Values/CharacterSheet.h>
#include <crime/CrimeTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool ValidAlarm(PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                              const ActorFacts& aVictim, uint64_t aLast);
[[nodiscard]] bool CheckLock(const Offence& aAlarm, const LockRoll& aLast);
[[nodiscard]] bool AcceptAlarm(PlayerId aHost, PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                               const ActorFacts& aVictim, uint64_t aLast);
[[nodiscard]] Accusation DecideViolence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim);
[[nodiscard]] Accusation DecideTheft(const TheftCall& aCall);
[[nodiscard]] Accusation DecideCaughtPicking(bool aHost, bool aPlaying, Suspect aVictim);
// Trespass and werewolf sightings.
[[nodiscard]] Accusation DecideSighting(bool aHost, bool aPlaying, Suspect aDoer);
[[nodiscard]] bool CanAlarm(const AlarmSite& aSite);
[[nodiscard]] uint32_t AlarmKeeper(const KeeperFacts& aKeeper);

[[nodiscard]] bool CountsOpening(bool aHost, bool aPlaying);
[[nodiscard]] LockStep DecideLock(const LockAttempt& aAttempt);
[[nodiscard]] bool AcceptsCaught(uint32_t aOpening, uint32_t aReply);
[[nodiscard]] std::optional<TheftTarget> LooseAlarm(TheftTarget aItem, bool aCreated, bool aSameCell, uint32_t aKeeper);
[[nodiscard]] SkillUpdates SentenceLoss(const CharacterSheet& aSheet, uint32_t aLosses);
[[nodiscard]] bool EvidenceTarget(HolderId aTarget, const ActorFacts& aCurrent);
[[nodiscard]] bool Evidence(const StackKey& aItem, ItemId aOwner);
[[nodiscard]] std::optional<Theft> ContainerAlarm(ActorLife aPlayer, const HolderTarget& aHolder, HolderAction aAction,
                                                  ItemId aOwner, const Amount& aMoved);
[[nodiscard]] std::optional<Theft> PickupAlarm(PlayerId aHost, const Taken& aTaken, ActorLife aPlayer);
// A granted theft has no proposer.
[[nodiscard]] bool WithdrawsAlarm(std::optional<PlayerId> aProposer, PlayerId aLeaving);
} // namespace Coop
