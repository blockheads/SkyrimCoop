#pragma once
#include <Functions/References.h>
#include <Havok/BodyEvents.h>
#include <Values/ActorMotion.h>
#include <WorkerView.h>
#include <atomic>
#include <mutex>
#include <optional>
#include <physics/BodyGroupTypes.h>
#include <physics/BodyPort.h>
#include <set>

struct Actor;
struct bhkNiCollisionObject;
struct TESForm;
struct hkbRagdollDriver;

namespace Coop::Native
{
class ActorCopies;
class Simulation final : public BodyPort
{
  public:
    Simulation(ActorCopies& aCopies, bool (*aCanAct)()) : m_copies(aCopies), m_canAct(aCanAct)
    {
    }
    [[nodiscard]] std::optional<BodyRead> Inspect(SubjectId aObject) const override;
    [[nodiscard]] BodyScene Read(const CopyView& aView, std::span<const ActorSource> aSources,
                                 std::span<const BodyId> aWatch, std::span<const BodyId> aSleeping) override;
    void Present(std::span<const BodyCommand> aCommands) override;
    uint64_t ModelOf(SubjectId aId) const override;
    bool SetMotion(const BodySetting& aSetting) override;
    std::optional<KeyframedPose> KeyframedPlace(SubjectId aObject) const override;
    bool PlaceKeyframed(SubjectId aObject, const KeyframedPose& aPose) override;
    void Clear(bool aReplaced) override;
    void Detach();
    void LoadStarts();
    void Change(const TESForm* apForm, uint32_t aFlags, char aAxis = {}) const;
    // Skyrim copies a moved body's node to its reference (19826). Notes how far the reference ends from the node.
    void FollowNode(bhkNiCollisionObject* apObject, uint32_t aChanged, Engine::SignatureOf<19826>* apReal) const;
    void Motion(const SetMotionTypeFunctor* apFunctor) const;
    void Interaction(const void* apListener, const InteractionEvent* apEvent, InteractionResult* apResult) const;
    bool Impulse(const Actor* apSwinger, const hkpRigidBody* apBody, const float* apImpulse) const;
    bool Hold(const Actor* apActor) const;
    std::optional<bool> Collision(uint32_t aFirst, uint32_t aSecond) const;
    void Driven(const hkbRagdollDriver* apDriver) const;

  private:
    struct ChangeEvent
    {
        bool placed{};
        char axis{};
        bool followed{}; // every move mark came from the reference following its node
        float followApart{};
    };
    // Items whose own fall no read has seen: in a load, where the jobs stand still, or with their 3D gone since.
    struct Unread
    {
        std::mutex lock;
        std::set<uint32_t> forms;
    };
    // By form. Kept outside the jobs, which stop during a load: that is when an item is stranded.
    struct Stranded
    {
        std::mutex lock;
        struct Item
        {
            uint32_t motion{};        // the motion type before
            std::optional<Grid> grid; // the cell it fell into
            bool operator==(const Item&) const = default;
        };
        std::map<uint32_t, Item> items;
    };
    struct Batch
    {
        std::map<uint32_t, ChangeEvent> changed;
        std::vector<ModelSetting> settings;
        std::map<const hkpRigidBody*, uint32_t> pushes;
    };
    struct Events
    {
        std::mutex lock;
        Batch batch;
        void Push(const hkpRigidBody* apBody);
        Batch Take();
    };
    struct Drive
    {
        std::vector<const hkpRigidBody*> bones;
        std::vector<RigidPose> velocities;
    };
    struct Jobs
    {
        std::shared_ptr<Events> events;
        const void* local{};
        std::set<const void*> controllers;
        std::set<const hkpRigidBody*> hand;
        std::set<const hkpRigidBody*> supported;
        std::set<const Actor*> copies;
        std::set<const Actor*> lying;
        std::map<const hkpRigidBody*, Drive> drives;
    };
    struct Model
    {
        uint32_t form{};
        const TESObjectREFR* identity{};
        const void* node{};
        std::vector<bhkWorldObject*> parts;
        std::vector<bhkWorldObject*> held;
        std::vector<bhkNiCollisionObject*> collisions;
        std::vector<bhkNiCollisionObject*> behind;
    };
    struct Filter
    {
        uint32_t form;
        const TESObjectREFR* identity;
        const void* node;
        const hkpRigidBody* body;
        uint16_t original;
        uint16_t applied;
    };
    using FilterMap = std::map<bhkWorldObject*, Filter>;
    static void Restore(const Filter& aFilter, bhkWorldObject* apIdentity);
    void ReleaseGrab(BodyId aId);
    void Groups(std::span<const BodyCommand> aCommands);
    void Apply(const BodyCommand& aCommand, const Model& aModel, Jobs& aJobs);
    void FollowFalls(std::span<const BodyCommand> aCommands, Jobs& aJobs);
    [[nodiscard]] WorkerView<Jobs>::Snapshot Active() const;
    void ReadStranded(BodyScene& aScene);
    struct Pass;
    void WatchReported(Pass& aPass);
    void ReadActor(Pass& aPass, Actor* apActor, ActorLife aLife, bool aCopy);
    void ReadLoose(Pass& aPass, BodyId aId);
    void FindContacts(BodyScene& aScene) const;
    static bool Observe(Model& aModel, BodyRead& aRead, TESObjectREFR& aObject, BodyId aId, BodyPhase aPhase);
    ActorCopies& m_copies;
    bool (*m_canAct)();
    std::atomic<bool> m_enabled;
    WorkerView<Jobs> m_jobs;
    std::shared_ptr<Jobs> m_next;
    std::map<BodyId, Model> m_scene;
    struct Copy
    {
        uint32_t form{};
        const TESObjectREFR* identity{};
    };
    std::map<BodyId, Copy> m_present; // This pass's copies.
    std::map<BodyId, Fall> m_falls;
    BodyId m_grabbedActor{};
    uint32_t m_grabHandle{};
    FilterMap m_filters;
    std::set<const bhkWorldObject*> m_moving;
    mutable Stranded m_stranded;
    mutable Unread m_unread;
    BodyGroups::MovingGroups m_groups;
};
} // namespace Coop::Native
