#pragma once
#include <copy/CopyTypes.h>
#include <kill_moves/PairCallbacks.h>
#include <span>

namespace Coop
{
// Valid only for the synchronous layout sweep inside PerformGrantedPair.
struct PairSweep
{
    virtual ~PairSweep() = default;
    [[nodiscard]] virtual bool Clear(const Sweep& aSweep) const = 0;
};

struct KillMovePort
{
    virtual ~KillMovePort() = default;
    virtual void Publish(std::shared_ptr<PairCallbacks> aInput, uint64_t aTick, std::span<const ActorSource> aSources,
                         const CopyView& aActors) = 0;
    // Withdraw jobs in both cases. Only a surviving world can release an actor's queued bit.
    virtual void Clear(const PairCallbacks& aInput, bool aReplaced) = 0;
    [[nodiscard]] virtual std::optional<PairEligibility> Eligibility(ActorLife aBody) const = 0;
    [[nodiscard]] virtual InstanceId ReserveInstance() = 0;
    [[nodiscard]] virtual std::optional<SwingState> ReadSwing(const Attack& aAttack) const = 0;
    // Admit the selected wind-up once. Player controls have already started the ordinary attack.
    [[nodiscard]] virtual bool WindUp(const Attack& aAttack) = 0;
    [[nodiscard]] virtual PairObservation Observe(const Attack& aAttack) const = 0;
    virtual void AllowClipDeath(const ActorKey& aVictim, bool aAllow) = 0;
    virtual void SetGraphRandom(const ActorKey& aActor, uint32_t aRandom) = 0;
    [[nodiscard]] virtual bool PerformGrantedPair(const PairAction& aAction, const PairSweep& aSweep) = 0;
    virtual void RestrictPlayer(const NativeInstance& aInstance) = 0;
    // The attacker's own game shows its player's kill move through the kill cam, as Skyrim's own pick does (41233).
    virtual void PlayKillCam(const NativeInstance& aInstance) = 0;
    virtual void StopHalf(const ActorKey& aActor, InstanceId aInstance) = 0;
    virtual void Restore(const PairActor& aBefore, InstanceId aInstance, bool aRestorePosition) = 0;
    // True means KillImpl was invoked. Its effect can be deferred, so observe instead of repeating it.
    [[nodiscard]] virtual bool Die(const ActorKey& aVictim, std::optional<ActorLife> aCredit) = 0;
    [[nodiscard]] virtual bool Award(const Fatality& aDeath) = 0;
};
} // namespace Coop
