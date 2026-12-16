#pragma once
#include <kill_moves/PairTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool SuppressContact(const NativeInstance& aPlaying, const Contact& aContact);
[[nodiscard]] bool PermitTask(const PairView& aView, const QueuedKill& aTask);
[[nodiscard]] bool MatchesTask(const Pair& aPair, const NativeInstance& aStarted, const QueuedKill& aTask);
[[nodiscard]] std::optional<Blow> ResolveBlow(const Pair& aPair, const NativeInstance& aStarted,
                                              const QueuedKill& aTask, const KillDelivery& aDelivery);
[[nodiscard]] KillQueueStep DecideQueuedKill(const KillQuery& aKill);
[[nodiscard]] HoldRelease DecideHoldRelease(const DeathHold& aHold);
[[nodiscard]] bool AllowsClipDeath(const Pair& aPair, PlayerId aLocal);
// The victim's earlier permission, once the pair can no longer kill.
[[nodiscard]] std::optional<bool> RestoredClipDeath(const PairRun& aRun, PlayerId aLocal);
[[nodiscard]] bool ConfirmsDeath(PlayerId aSender, const Pair& aPair, const ActorFacts& aVictim);
// A death the victim's owner confirmed but no credited blow settled before the pair ended.
[[nodiscard]] bool OwesDeath(bool aConfirmed, const ActorFacts& aVictim);
[[nodiscard]] std::optional<ActorLife> DeathAfterLeaving(const Pair& aPair, bool aConfirmed, ActorLife aGone);
enum class DeathStep : uint8_t
{
    Wait,
    Die,
    Done
};
[[nodiscard]] DeathStep DecideDeathPlayback(WorldId aWorld, ActorLife aVictim, bool aSubmitted,
                                            const std::optional<PairActor>& aSeen);
[[nodiscard]] std::optional<Fatality> AcceptBlow(PlayerId aSender, const Pair& aPair, const ActorFacts& aAttacker,
                                                 const ActorFacts& aVictim, const Blow& aBlow);
[[nodiscard]] std::optional<ActorLife> NativeCredit(ActorLife aKiller, ActorLife aVictim, ActorLife aLocal,
                                                    bool aVictimPlayer);
} // namespace Coop
