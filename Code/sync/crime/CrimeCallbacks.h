#pragma once
#include <crime/CrimeTypes.h>
#include <map>
#include <mutex>

namespace Coop
{
struct CrimeCallbacks
{
    virtual ~CrimeCallbacks() = default;
    virtual void Changed() = 0;
    virtual void Alarm(Offence aAlarm) = 0;
    virtual void Report(BountyLine aLine) = 0;
    virtual void Confiscate(Confiscation aOrder) = 0;
    virtual void Paid(FinePaid aFine) = 0;
    virtual void Served(JailSentence aSentence) = 0;
    // The two opaque tokens are compared only, and only inside one world's callbacks.
    // Each worker assignment supersedes that process's pending record.
    void Assign(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness, bool aNpc, int32_t aLevel,
                ActorLife aDoer = {});
    [[nodiscard]] PendingWitness Pending(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness) const;
    void Resolved(uintptr_t aProcess, uintptr_t aCrime);
    [[nodiscard]] static Accusation Violence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim);
    [[nodiscard]] static Accusation TheftRoute(const TheftCall& aCall);
    [[nodiscard]] static Accusation CaughtRoute(bool aHost, bool aPlaying, Suspect aVictim);
    [[nodiscard]] static Accusation SightingRoute(bool aHost, bool aPlaying, Suspect aDoer);
    [[nodiscard]] static bool CanAlarm(const AlarmSite& aSite);
    [[nodiscard]] static uint32_t Keeper(const KeeperFacts& aKeeper);
    [[nodiscard]] static bool CountsOpening(bool aHost, bool aPlaying);
    [[nodiscard]] static LockStep Lock(const LockAttempt& aAttempt);
    [[nodiscard]] static bool AcceptsCaught(uint32_t aOpening, uint32_t aReply);
    [[nodiscard]] static bool AsksForDoer(bool aReplaying, bool aPlayerTarget);
    [[nodiscard]] static std::optional<int32_t> Detection(const DetectionQuery& aQuery);
    [[nodiscard]] static WitnessStep Witness(const PendingWitness& aFinding, bool aPlaying, bool aDoerPresent,
                                             bool aDetected);
    [[nodiscard]] static WarningTarget Suspected(Suspect aWho);
    [[nodiscard]] static WarningTarget Warning(bool aPlayerSlot, bool aThief, bool aDeparted);
    [[nodiscard]] static bool MayHoldGrudge(const GrudgeParties& aParties);
    [[nodiscard]] static bool Grudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown);
    [[nodiscard]] static std::optional<TheftTarget> TheftAlarm(TheftTarget aItem, bool aCreated, bool aSameCell,
                                                               uint32_t aKeeper);
    [[nodiscard]] static bool ReactsToParty(int32_t aNative, bool aIgnoresCrime);
    [[nodiscard]] static CopyUpkeep Upkeep(bool aCopyAttacked, bool aPartyAttacked, bool aChanged, bool aDetect,
                                           bool aProcess);
    [[nodiscard]] static TrespassMark Trespass(bool aCell, bool aPartyTrespasses, bool aWarned);
    [[nodiscard]] static bool UsesPartyRecord(Suspect aWho);
    [[nodiscard]] static bool AnnouncesBounty(const BountyEvent& aEvent);
    [[nodiscard]] static bool RunsPunishment(bool aHost, bool aPlaying, uint32_t aFaction);
    [[nodiscard]] static bool JailBegan(uint32_t aFaction, uint32_t aJailFaction, int32_t aSentence);
    [[nodiscard]] static std::vector<ActorLife> Fighters(std::span<const GuardFacts> aGuards);
    [[nodiscard]] static SettleStep Settle(Suspect aWho);
    [[nodiscard]] static SentencePlan Sentence(bool aSession, bool aHost, bool aPlaying, int32_t aBounty);
    [[nodiscard]] static SeizurePlan Seizure(const SeizureFacts& aFacts);

  private:
    mutable std::mutex m_mutex;
    std::map<uintptr_t, WitnessFinding> m_pending;
};
} // namespace Coop
