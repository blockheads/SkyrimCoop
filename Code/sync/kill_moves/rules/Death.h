#pragma once
#include <kill_moves/PairTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool SuppressContact(const NativeInstance& aPlaying, const Contact& aContact);
[[nodiscard]] bool PermitTask(const PairView& aView, const QueuedKill& aTask);
[[nodiscard]] bool MatchesTask(const Pair& aPair, const NativeInstance& aStarted, const QueuedKill& aTask);
// A signal of another pair, or of one that has not started or is over, is not this pair's blow.
[[nodiscard]] bool ReachesBlow(const ClipBlow& aSignal);
[[nodiscard]] std::optional<Blow> ResolveBlow(const Pair& aPair, const NativeInstance& aStarted,
                                              const QueuedKill& aTask, const KillDelivery& aDelivery);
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
// The killer a native kill names (37896 writes it to +0x108). The game that owns the victim always names it. Another
// game names it on an NPC's copy, unless the killer is its own player: that would count the kill again.
[[nodiscard]] std::optional<ActorLife> KillCredit(ActorLife aKiller, ActorLife aLocal, bool aVictimPlayer, bool aOwned);
} // namespace Coop
