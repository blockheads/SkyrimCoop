#pragma once
#include <Values/Justice.h>
#include <crime/CrimeTypes.h>

namespace Coop
{
// The host's character holds the party's one criminal record.
[[nodiscard]] bool UsesPartyRecord(Suspect aWho);
[[nodiscard]] WarningTarget SuspectOfWarning(Suspect aWho);
[[nodiscard]] WarningTarget Warned(bool aPlayerSlot, bool aThief, bool aDeparted);
[[nodiscard]] bool AnnouncesBounty(const BountyEvent& aEvent);

[[nodiscard]] bool RunsPunishment(bool aHost, bool aPlaying, uint32_t aFaction);
// Synchronized animation can defer the entire operation to a later 40655.
[[nodiscard]] bool JailBegan(uint32_t aFaction, uint32_t aJailFaction, int32_t aSentence);
[[nodiscard]] std::vector<ActorLife> PaidFighters(std::span<const GuardFacts> aGuards);
[[nodiscard]] SettleStep SettleFighter(Suspect aWho);
[[nodiscard]] SentencePlan PlanSentence(bool aSession, bool aHost, bool aPlaying, int32_t aBounty);
[[nodiscard]] bool LosesProgress(const ServedTime& aServed);

[[nodiscard]] SeizurePlan PlanSeizure(const SeizureFacts& aFacts);
[[nodiscard]] std::vector<Quantity> CollectEvidence(PlayerId aHost, PlayerId aPlayer, ActorLife aBody,
                                                    const Confiscation& aOrder, const Bag& aBag);
struct ReturnProgress
{
    int32_t left{};
    bool failed{};
};
[[nodiscard]] ReturnProgress CountReturned(int32_t aRequested, int32_t aMoved);
} // namespace Coop
