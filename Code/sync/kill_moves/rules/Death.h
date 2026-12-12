#pragma once
#include <kill_moves/PairTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool SuppressContact(const NativeInstance& aPlaying, const Contact& aContact);
[[nodiscard]] bool MatchesTask(const Pair& aPair, const NativeInstance& aStarted, const QueuedKill& aTask);
[[nodiscard]] std::optional<Blow> ResolveBlow(const Pair& aPair, const NativeInstance& aStarted,
                                              const QueuedKill& aTask, const KillDelivery& aDelivery);
enum class DeathStep : uint8_t
{
    Wait,
    Die,
    Done
};
[[nodiscard]] DeathStep DecideDeathPlayback(WorldId aWorld, ActorLife aVictim, const std::optional<PairActor>& aSeen);
[[nodiscard]] std::optional<Fatality> AcceptBlow(PlayerId aSender, const Pair& aPair, const ActorFacts& aAttacker,
                                                 const ActorFacts& aVictim, const Blow& aBlow);
[[nodiscard]] std::optional<ActorLife> NativeCredit(const QueuedKill& aTask, ActorLife aLocal, bool aStarter);
} // namespace Coop
