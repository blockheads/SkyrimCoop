#pragma once

#include <Functions/Actor.h>
#include <Functions/Havok.h>
#include <Functions/Pairs.h>
#include <kill_moves/KillMovePort.h>
#include <map>
#include <mutex>
#include <span>

namespace Coop::Native
{
class ActorCopies;

// Use the keys published by ActorAnimation. The handle is needed only for an owned NPC.
struct PairBinding
{
    ActorKey key;
    uint32_t handle{};
    bool player{};
    bool copy{};
};

struct PairEligibility
{
    ActorKey key;
    bool player{};
    bool copy{};
    bool dead{};
    bool processMe{};
    bool playerSummon{};
};

struct PairEvents
{
    // These observers can run inside the engine. Read published facts and post values only.
    bool (*select)(const Attack&, PairSource);
    void (*hit)(ActorLife, uint64_t);
    bool (*protect)(ActorLife);
    bool (*suppress)(const Contact&, bool aStarting);
    std::optional<ActorLife> (*queued)(const QueuedKill&);
    void (*cancelled)(CancelKill);
    void (*delivered)(KillDelivery);
    void (*ended)(PairEnded);

    // Between frames. Accepted victim playback can supply its own nullable native credit.
    bool (*eligible)(const PairEligibility&);
    std::optional<ActorLife> (*credit)(const ActorKey&);
    void (*award)(const Fatality&);
};

class Pairs final : public KillMovePort
{
  public:
    Pairs(ActorCopies& aCopies, PairEvents aEvents) : m_copies(aCopies), m_events(aEvents)
    {
    }

    // One complete publication per native update. Retire the previous world's bindings before a load.
    void Publish(WorldId aWorld, uint64_t aTick, std::span<const PairBinding> aActors);
    void Forget(const void* apManager);
    void Clear();
    [[nodiscard]] bool HasPending() const;
    [[nodiscard]] std::optional<PairEligibility> Eligibility(ActorLife aBody) const;
    [[nodiscard]] bool ClipDeathAllowed(const ActorKey& aKey) const;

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

    // Native entry points for Hooks::BindPairs.
    uint8_t Action(ActorMediator*, TESActionData*, Engine::SignatureOf<38949>*);
    int Start(void*, TESActionData*, Engine::SignatureOf<32803>*);
    void Hit(Actor*);
    void Participant(BGSSynchronizedAnimationInstance*, uint32_t, const BSFixedString*);
    bool Member(BGSSynchronizedAnimationInstance*, uint32_t, bool);
    bool Layout(BGSSynchronizedAnimationInstance*, Engine::SignatureOf<32792>*);
    bool SweepClear(bhkCharacterController*, const void*, bool);
    void Activate(BGSSynchronizedAnimationInstance*);
    void Deactivate(BGSSynchronizedAnimationInstance*, Engine::SignatureOf<32797>*);
    bool ContactRaised(const BSRagdollContactListener*, const hkpContactPointEvent*, bool, bool);
    bool Protected(TESObjectREFR*) const;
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
        bool starting{true};
        bool activated{};
        bool ended{};
        bool finishing{};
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
        const Actor* identity{};
        const void* model{};
        const void* manager{};
        const void* graph{};
        Swing swing;
        bool clipDeath{};
        bool seeded{};
        std::optional<Scene> scene;
        std::optional<Recovery> recovery;
    };
    struct Job
    {
        QueuedKill queued;
        uint32_t handle{};
        const Actor* identity{};
        std::optional<ActorLife> credit;
        bool cancelled{};
        bool delivered{};
    };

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
    [[nodiscard]] uint64_t Tick() const;
    [[nodiscard]] static Location Position(const Actor& aActor);
    static void Place(Actor& aActor, const Location& aPlace);
    void Cancel(const Job& aJob) const;

    static thread_local Job* s_pending;
    static thread_local Job* s_dispatch;
    ActorCopies& m_copies;
    const PairEvents m_events;
    // Hold only for value transfers. Never call the engine or a subscriber under this lock.
    mutable std::mutex m_lock;
    std::map<SubjectId, Entry> m_actors;
    std::map<const void*, Job> m_jobs;
    uint32_t m_dispatching{};
    uint64_t m_tick{};
    uint64_t m_nextSwing{};
    uint64_t m_nextInstance{};
    uint64_t m_nextTask{};
};
} // namespace Coop::Native
