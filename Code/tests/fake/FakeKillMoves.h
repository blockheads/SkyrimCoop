#pragma once
#include <functional>
#include <kill_moves/KillMovePort.h>
#include <map>
#include <vector>

namespace Coop::Tests
{
struct FakeKillMoves final : KillMovePort
{
    explicit FakeKillMoves(std::map<SubjectId, Location>& aPositions) : positions(aPositions)
    {
    }
    std::map<SubjectId, Location>& positions;
    std::map<SubjectId, PairActor> actors;
    std::vector<Attack> swings;
    std::vector<PairAction> calls;
    std::vector<ActorKey> stopped;
    std::vector<Fatality> awards;
    std::vector<ActorKey> deaths;
    uint64_t instance{};
    uint64_t tick{900};
    bool blocked{}, otherSweep{}, noPartner{}, missingFlag{}, fail{}, stopBoth{true};
    int restrictions{};
    std::function<void()> nested;
    std::function<void(ActorLife)> restored;

    void WindUp(const Attack& aAttack) override;
    [[nodiscard]] PairObservation Observe(const Attack& aAttack) const override;
    void AllowClipDeath(const ActorKey& aVictim, bool aAllow) override;
    void SetGraphRandom(const ActorKey& aActor, uint32_t aRandom) override;
    [[nodiscard]] bool PerformGrantedPair(const PairAction& aAction, const PairSweep& aSweep) override;
    void RestrictPlayer(const NativeInstance& aInstance) override;
    void StopHalf(const ActorKey& aActor, InstanceId aInstance) override;
    void Restore(const PairActor& aBefore, InstanceId aInstance, bool aRestorePosition) override;
    void Die(const ActorKey& aVictim) override;
    void Award(const Fatality& aDeath) override;
    [[nodiscard]] PairActor& At(ActorLife aBody)
    {
        auto& actor = actors.at(aBody.actor);
        actor.place = positions.at(aBody.actor);
        return actor;
    }

  private:
    [[nodiscard]] PairActor* Resolve(const ActorKey& aKey);
};
} // namespace Coop::Tests
