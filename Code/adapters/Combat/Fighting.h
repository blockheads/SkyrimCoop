#pragma once
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <Functions/References.h>
#include <WorkerView.h>
#include <atomic>
#include <combat/CombatPort.h>
#include <set>

struct ActorKillCredit;
struct CombatGroup;
struct CombatTargetSelectorStandard;
namespace Coop::Native
{
class ActorCopies;
class Reference;
class Fighting final : public CombatPort
{
  public:
    using Die = bool (*)(const ActorKey&, std::optional<ActorLife>);
    using ProtectionCheck = bool (*)(TESObjectREFR*);
    Fighting(ActorCopies& aCopies, bool (*aCanAct)(), Die aDie, ProtectionCheck aProtected)
        : m_copies(aCopies), m_canAct(aCanAct), m_die(aDie), m_protected(aProtected)
    {
    }
    void Publish(std::shared_ptr<CombatCallbacks> aInput, const CopyView& aActors,
                 std::span<const ActorSource> aSources, const Opponents& aEnemies, uint64_t aNow) override;
    void Clear(const CombatCallbacks& aInput) override;
    void DetachJobs();
    [[nodiscard]] std::optional<Fight> Observe(ActorLife aActor) const override;
    bool Present(PlayerId aOwner, const Fight& aFight) override;
    [[nodiscard]] std::optional<int32_t> Tolerance(const Strike& aHit) const override;
    [[nodiscard]] HitResult Apply(const Strike& aHit, HitReaction aReaction) override;
    [[nodiscard]] bool Fall(const ActorKey& aCopy, std::optional<ActorLife> aKiller) override;
    [[nodiscard]] bool Award(ActorLife aVictim) override;
    void ShowHealth(ActorLife aActor) override;

    uint64_t Process(TESObjectREFR* apTarget, HitData* apHit, Engine::SignatureOf<38586>* apReal) const;
    bool Damage(Actor* apVictim, float aDamage, Actor* apHitter, bool aRaw, Engine::SignatureOf<37335>* apReal) const;
    void Deal(Actor* apActor, Actor* apTarget, void* apArrow, bool aLeft, Engine::SignatureOf<38627>* apReal) const;
    bool Stagger(Actor* apVictim, float aMagnitude, Actor* apHitter) const;
    [[nodiscard]] bool Killed(const ActorKillCredit* apEvent) const;
    void Health(Actor* apVictim, Actor* apHitter, float aDelta) const;
    Actor* Eligibility(Actor* apVictim, Actor* apHitter) const;
    bool IgnoreAttack(Actor* apVictim, Actor* apHitter) const;
    static bool IgnoreSkill();
    [[nodiscard]] static const Actor* Swinger();
    static void* Swing(void* apActor, Engine::SignatureOf<38628>* apReal);
    bool Together(Actor* apActor, const TESObjectREFR* apTarget) const;
    bool Sweep(void* apCollector) const;
    void Impact(Projectile* apShot, void* apCollector) const;
    void Stop(Actor* apActor, Engine::SignatureOf<38566>* apReal) const;
    // Another game runs this actor's combat, or all of this group's.
    bool Held(Actor* apActor) const;
    bool Held(CombatGroup* apGroup) const;
    bool Update(Actor* apActor) const;
    void Select(CombatTargetSelectorStandard* apSelector, uint32_t* apResult) const;
    bool Hostile(Actor* apActor, Actor* apOther) const;
    bool Attack(Actor* apActor, Actor* apOther, int32_t aAggression, uint8_t aFlags,
                Engine::SignatureOf<37534>* apReal) const;

    // Read-only identity and retained handle resolution for native reactions.
    struct Body
    {
        ActorLife life;
        CombatSide side{};
        const Actor* identity{};
        uint32_t form{};
        bool dead{};
        uint32_t mount{};
        uint32_t handle{};
        const AIProcess* process{};
        [[nodiscard]] bool Player() const;
        bool operator==(const Body&) const = default;
    };
    struct View
    {
        WorldId world{};
        std::shared_ptr<CombatCallbacks> input;
        std::set<uint32_t> copies;
        Opponents opponents;
        std::map<SubjectId, Body> actors;
        std::map<const Actor*, SubjectId> identities;
        [[nodiscard]] const Body* Find(const Actor* apActor) const;
        [[nodiscard]] Reference Resolve(ActorLife aBody) const;
    };
    [[nodiscard]] WorkerView<View>::Snapshot Actors() const
    {
        return Read();
    }
    bool Protected(Actor* apActor) const;
    void Value(ActiveEffect*, Actor*, float, unsigned, Engine::SignatureOf<35086>*) const;

  private:
    [[nodiscard]] HitRoute Route(const Body* apFrom, const Body* apTo, Actor* apVictim, bool aReflection = false) const;
    [[nodiscard]] bool Filter(Actor* apActor, void* apCollector) const;
    void Listen(bool aEnable);
    bool m_listening{};
    void Release(const View& aView);
    // Another copy already in this owner's group.
    [[nodiscard]] ActorLife Comrade(const View& aView, SubjectId aActor, uint64_t aGroup) const;
    struct Holder
    {
        ActorLife life;
        uint32_t handle{};
        uint64_t group{};
    };
    ActorCopies& m_copies;
    bool (*m_canAct)();
    Die m_die;
    ProtectionCheck m_protected;
    [[nodiscard]] bool Active() const
    {
        return m_state.load(std::memory_order_acquire) == State::Ready;
    }
    [[nodiscard]] WorkerView<View>::Snapshot Read() const
    {
        return Active() ? m_jobs.Pin() : nullptr;
    }
    enum class State : uint8_t
    {
        Idle,
        Publishing,
        Ready,
        Detached
    };
    std::atomic<State> m_state{State::Idle};
    std::atomic<bool> m_hostility;
    std::atomic<bool> m_riders;
    std::atomic<uint64_t> m_now;
    WorkerView<View> m_jobs;
    std::vector<Body> m_rows;
    std::shared_ptr<CombatCallbacks> m_input;
    std::map<SubjectId, Holder> m_held;
};
} // namespace Coop::Native
