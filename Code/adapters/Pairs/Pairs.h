#pragma once

#include <Functions/Actor.h>
#include <Functions/Havok.h>
#include <Functions/Pairs.h>
#include <WorkerView.h>
#include <atomic>
#include <kill_moves/KillMovePort.h>
#include <kill_moves/PairCallbacks.h>
#include <map>
#include <mutex>
#include <span>

struct MiddleProcess;

namespace Coop::Native
{
class ActorCopies;
class ActorAnimation;

// Use the keys published by ActorAnimation. The handle is needed only for an owned NPC.
struct PairBinding
{
    ActorKey key;
    uint32_t handle{};
    bool player{};
    bool copy{};
    bool operator==(const PairBinding&) const = default;
};

class Pairs final : public KillMovePort
{
  public:
    Pairs(ActorCopies& aCopies, const ActorAnimation& aAnimation, bool (*aCanAct)())
        : m_copies(aCopies), m_animation(aAnimation), m_canAct(aCanAct)
    {
    }

    // One complete publication per native update. Retire the previous world's bindings before a load.
    void Publish(std::shared_ptr<PairCallbacks> aInput, uint64_t aTick, std::span<const ActorSource> aSources,
                 const CopyView& aActors) override;
    void DetachJobs();
    void Forget(const void* apManager);
    void Clear(const PairCallbacks& aInput, bool aReplaced) override;
    [[nodiscard]] bool HasPending() const;
    [[nodiscard]] std::optional<PairEligibility> Eligibility(ActorLife aBody) const override;
    [[nodiscard]] bool OwnsGraph(const ActorKey& aKey) const;
    [[nodiscard]] bool ClipDeathAllowed(const ActorKey& aKey) const;

    [[nodiscard]] InstanceId ReserveInstance() override;
    [[nodiscard]] std::optional<SwingState> ReadSwing(const Attack& aAttack) const override;
    [[nodiscard]] bool WindUp(const Attack& aAttack) override;
    [[nodiscard]] PairObservation Observe(const Attack& aAttack) const override;
    void AllowClipDeath(const ActorKey& aVictim, bool aAllow) override;
    void SetGraphRandom(const ActorKey& aActor, uint32_t aRandom) override;
    [[nodiscard]] bool PerformGrantedPair(const PairAction& aAction) override;
    void RestrictPlayer(const NativeInstance& aInstance) override;
    void PlayKillCam(const NativeInstance& aInstance) override;
    void StopHalf(const ActorKey& aActor, InstanceId aInstance) override;
    void Restore(const PairActor& aBefore, InstanceId aInstance, bool aRestorePosition) override;
    [[nodiscard]] bool Die(const ActorKey& aVictim, std::optional<ActorLife> aCredit) override;
    [[nodiscard]] bool Award(const Fatality& aDeath) override;

    // Native entry points for Hooks::BindPairs.
    uint8_t Action(ActorMediator*, TESActionData*, Engine::SignatureOf<38949>*);
    int Start(void*, TESActionData*, Engine::SignatureOf<32803>*);
    void Hit(Actor*);
    void Participant(BGSSynchronizedAnimationInstance*, uint32_t, const BSFixedString*);
    bool Member(BGSSynchronizedAnimationInstance*, uint32_t, bool);
    bool Layout(BGSSynchronizedAnimationInstance*, Engine::SignatureOf<32792>*);
    static bool SweepClear(bool aClear);
    void Activate(BGSSynchronizedAnimationInstance*);
    void Deactivate(BGSSynchronizedAnimationInstance*, Engine::SignatureOf<32797>*);
    bool ContactRaised(const BSRagdollContactListener*, const hkpContactPointEvent*, bool, bool);
    bool Protected(const TESObjectREFR*) const;
    void QueueKill(Actor*, Actor*, float, bool, bool, QueueKillCaller, Engine::SignatureOf<37316>*);
    void Push(TaskQueueInterface*, const BSPackedTask*, Engine::SignatureOf<36993>*);
    void Link(const BSPackedTask*, const void*);
    void Unlink(const void*, const BSPackedTask*, bool);
    void Dispatch(const BSPackedTask*, Engine::SignatureOf<36991>*);
    void Kill(Actor*, Actor*, float, bool, bool, KillCaller, Engine::SignatureOf<37896>*);

  private:
    struct Scene
    {
        const void* address{}; // Equality only. The manager owns its lifetime.
        PairEnded pair;
        bool activated{};
        bool ended{};
        bool finishing{};
        bool struck{};
    };
    struct Recovery
    {
        uint32_t killer{};
        uint32_t assigned{};
        bool held{};
        bool camera{};
        uint32_t target{};
    };
    struct Swing
    {
        uint64_t id{};
        ActorKey target;
        bool admitted{};
        bool hit{};
    };
    struct Entry
    {
        PairBinding binding;
        std::shared_ptr<PairCallbacks> input;
        const Actor* identity{};
        const void* model{};
        const void* manager{};
        const void* graph{};
        Swing swing;
        bool clipDeath{};
        bool seeded{};
        std::optional<Scene> scene;
        std::optional<Recovery> recovery;
        // Still the same actor, model and graph.
        [[nodiscard]] bool Matches(const Entry& aOther) const
        {
            return binding.key == aOther.binding.key && binding.handle == aOther.binding.handle &&
                   identity == aOther.identity && model == aOther.model && manager == aOther.manager &&
                   graph == aOther.graph;
        }
    };
    struct Job
    {
        QueuedKill queued;
        uint32_t handle{};
        const Actor* identity{};
        // Equality key for the queued flag only. An address can be reused, so this cannot authorize playback.
        const MiddleProcess* middle{};
        std::shared_ptr<PairCallbacks> input;
        KillPermission permission;
        bool delivered{};
    };

    [[nodiscard]] std::optional<Entry> Bind(const PairBinding& aBinding,
                                            const std::shared_ptr<PairCallbacks>& aInput) const;
    void NoteBlow(const ActorKey& aVictim, const NativeInstance& aPair);
    [[nodiscard]] std::optional<Entry> Read(ActorLife aBody) const;
    [[nodiscard]] std::optional<Entry> Read(const ActorKey& aKey) const;
    [[nodiscard]] std::optional<Entry> Identify(const Actor* apActor) const;
    [[nodiscard]] bool Current(const Entry& aEntry, Actor* apActor) const;
    [[nodiscard]] std::optional<NativeInstance> Membership(const Entry& aEntry, const Actor& aActor) const;
    [[nodiscard]] bool Detached(const Entry& aEntry, Actor* apActor, InstanceId aInstance) const;
    [[nodiscard]] std::optional<PairActor> ObserveActor(ActorLife aBody, const std::string& aEvent) const;
    static PairEligibility Facts(const Entry& aEntry, const Actor& aActor);
    static void ReleaseHold(const Entry& aEntry, Actor& aActor);
    [[nodiscard]] bool Ready(const Entry& aEntry, Actor& aActor, const std::string& aEvent) const;
    [[nodiscard]] bool Free(const Entry& aRow, Actor* apActor) const;
    [[nodiscard]] bool Remember(const Entry& aRow, const Actor& aActor, uint32_t aKiller);
    [[nodiscard]] bool Granted(const PairAction& aAction, const Entry& aLead) const;
    [[nodiscard]] uint64_t Tick() const;
    static void Place(Actor& aActor, const Location& aPlace);
    void Cancel(const Job& aJob) const;
    static void ReleaseQueued(const Job& aJob);
    void ReleasePending(const PairCallbacks& aLeaving);
    void DrainDiscarded(const PairCallbacks* apLeaving = nullptr);

    static thread_local Job* s_pending;
    static thread_local Job* s_dispatch;
    ActorCopies& m_copies;
    const ActorAnimation& m_animation;
    bool (*m_canAct)();
    // Hold only for value transfers. Never call the engine or a subscriber under this lock.
    mutable std::mutex m_lock;
    std::shared_ptr<PairCallbacks> m_input;
    // One inbox per world. Its claims can change synchronously inside a native start.
    struct GraphReader
    {
        std::shared_ptr<const PairCallbacks> input;
    };
    WorkerView<GraphReader> m_graphReader;
    bool m_detached{};
    std::map<SubjectId, Entry> m_actors;
    uint64_t m_tick{};
    uint64_t m_nextSwing{};
    uint64_t m_nextInstance{};

    // Link and Unlink run under Skyrim's queue spin lock. Only transfer existing map nodes
    // under this mutex. Never nest locks, allocate, publish actors or call an inbox here.
    std::mutex m_taskLock;
    std::map<const void*, Job> m_jobs;
    std::multimap<const void*, Job> m_discarded;
    std::atomic<uint32_t> m_pendingJobs;
    std::atomic<uint64_t> m_nextTask;
};
} // namespace Coop::Native
