#pragma once
#include <fake/FakeDeathEvents.h>
#include <functional>
#include <kill_moves/KillMovePort.h>
#include <kill_moves/PairCallbacks.h>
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
    // Task 10 sets this bit at enqueue and clears it before native dispatch.
    struct PendingTask
    {
        ActorKey target;
        uint64_t process{};
    };
    std::map<SubjectId, uint64_t> processes;
    std::map<SubjectId, PendingTask> queued;
    std::vector<Attack> swings;
    std::vector<PairAction> calls;
    std::vector<ActorKey> stopped;
    std::vector<Fatality> awards;
    // ActionDeath (5DD59) evaluates GetPairedAnimation (cond 313, 21580 -> IsInInstance):
    // a giant, bear or spriggan picks Ragdoll while in an instance and DeathAnimation once out.
    enum class DeathBranch : uint8_t
    {
        DeathAnimation,
        Ragdoll
    };
    std::vector<ActorKey> deaths;
    std::map<SubjectId, DeathBranch> deathBranch;
    std::map<SubjectId, FakeDeathEvents> events;
    std::vector<std::optional<ActorLife>> credits;
    std::map<SubjectId, PairEligibility> eligibility;
    uint64_t instance{};
    uint64_t tick{};
    std::map<SubjectId, SwingState> swingStates;
    std::shared_ptr<PairCallbacks> input;
    bool refuseAward{};
    bool blocked{}, otherSweep{}, noPartner{}, missingFlag{}, fail{}, stopBoth{true};
    bool refuseDeath{}, holdDeath{};
    int restrictions{};
    std::vector<NativeInstance> killCams;
    int cutByDeath{};
    std::function<void()> nested;
    std::function<void(ActorLife)> restored;

    void Publish(std::shared_ptr<PairCallbacks> aInput, uint64_t aTick, std::span<const ActorSource>,
                 const CopyView&) override;
    void Clear(const PairCallbacks& aInput, bool aReplaced) override;
    [[nodiscard]] bool OwnsTask(const PendingTask& aTask) const;
    [[nodiscard]] bool Pick(PairCallbacks& aInput, const Attack& aAttack, PairSource aSource = PairSource::Selection);
    [[nodiscard]] std::optional<PairEligibility> Eligibility(ActorLife aBody) const override;
    [[nodiscard]] InstanceId ReserveInstance() override
    {
        return InstanceId{++instance};
    }
    [[nodiscard]] std::optional<SwingState> ReadSwing(const Attack& aAttack) const override;
    [[nodiscard]] bool WindUp(const Attack& aAttack) override;
    [[nodiscard]] PairObservation Observe(const Attack& aAttack) const override;
    void AllowClipDeath(const ActorKey& aVictim, bool aAllow) override;
    void SetGraphRandom(const ActorKey& aActor, uint32_t aRandom) override;
    [[nodiscard]] bool PerformGrantedPair(const PairAction& aAction, const PairSweep& aSweep) override;
    void RestrictPlayer(const NativeInstance& aInstance) override;
    void PlayKillCam(const NativeInstance& aInstance) override;
    void StopHalf(const ActorKey& aActor, InstanceId aInstance) override;
    void Restore(const PairActor& aBefore, InstanceId aInstance, bool aRestorePosition) override;
    [[nodiscard]] bool Die(const ActorKey& aVictim, std::optional<ActorLife> aCredit) override;
    [[nodiscard]] bool Award(const Fatality& aDeath) override;
    // A victim clip's KillMoveEnd (EndKillMove 38614) clears the kill flag in its blow's update.
    void EndKillMove(ActorLife aVictim)
    {
        actors.at(aVictim.actor).killFlag = false;
    }
    // A wolf's clip sends KillActor (42838) about a second before its PairEnd and KillMoveEnd.
    void Strike(ActorLife aVictim)
    {
        actors.at(aVictim.actor).struck = true;
    }
    [[nodiscard]] PairActor& At(ActorLife aBody)
    {
        auto& actor = actors.at(aBody.actor);
        actor.place = positions.at(aBody.actor);
        return actor;
    }

  private:
    std::map<SubjectId, SelectedSwing> m_selected;
    [[nodiscard]] PairActor* Resolve(const ActorKey& aKey);
};
} // namespace Coop::Tests
