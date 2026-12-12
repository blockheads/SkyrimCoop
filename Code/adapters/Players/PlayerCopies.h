#pragma once
#include <atomic>
#include <copy/CopyPort.h>
#include <memory>
#include <movement/MovementPort.h>

struct Actor;
struct TESNPC;

namespace Coop::Native
{
class Reference;
// 63355 can destroy a manager and Skyrim can reuse both addresses between frames.
struct GraphLifetime
{
    GraphLifetime(const void* apManager, const void* apGraph) : manager(apManager), address(apGraph)
    {
    }
    const void* manager;
    const void* address;
    std::atomic<bool> retired;
};

struct CopyGraph
{
    ActorKey key;
    const Actor* holder{};
    std::shared_ptr<GraphLifetime> graph;
};

// Only the frame thread resolves handles or mutates this registry. Jobs see a pointer
// for equality only, paired with its form number and a value copy of the movement target.
class PlayerCopies final : public CopyPort, public MovementPort
{
  public:
    [[nodiscard]] std::optional<ActorReport> ReadPlayer() const override;
    [[nodiscard]] std::vector<RegistrationChange> Changes() override;
    bool Clear(bool aReplaced) override;
    [[nodiscard]] std::optional<NativeActor> Observe(WorldId aWorld, SubjectId aId) const override;
    void Create(WorldId aWorld, ActorLife aBody, const Appearance& aLooks) override;
    void Retire(const PlaybackActor& aActor) override;
    void SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks) override;
    void Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints) override;
    void Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems) override;
    void Equip(const PlaybackActor& aActor, const Hands& aHands) override;
    void Restore(const PlaybackActor& aActor, const ActorCondition& aState) override;
    [[nodiscard]] std::optional<Location> ReadLocation() const override;
    [[nodiscard]] std::optional<Controller> ObserveController(WorldId aWorld, ActorLife aBody) const override;
    void Place(const ActorKey& aKey, const Location& aPlace) override;
    void SetDriveTargets(std::span<const Controller> aTargets) override;

    [[nodiscard]] std::vector<CopyGraph> Graphs() const;
    [[nodiscard]] Reference Resolve(const ActorKey& aKey);
    [[nodiscard]] bool Owns(const Actor* apActor) const;
    [[nodiscard]] bool Step(Actor* apActor, float aDelta) const;

  private:
    struct Body
    {
        const Actor* identity{};
        uint32_t form{};
        std::optional<Location> goal;
        [[nodiscard]] bool Matches(const Actor* apActor) const;
    };
    struct Entry
    {
        [[nodiscard]] Reference Resolve() const;
        Body body;
        ActorKey key;
        uint32_t handle{};
        const TESNPC* base{};
        const void* model{};
        std::shared_ptr<GraphLifetime> graph;
        bool process{};
        bool material{};
        Hands hands;
        std::vector<Tints::Entry> painted;
    };

    [[nodiscard]] static bool Remove(const Entry& aEntry);
    void Publish();
    void Refresh(Entry& aEntry, Actor& aActor);
    [[nodiscard]] Entry* Find(const ActorKey& aKey);
    std::atomic<std::shared_ptr<const std::vector<Body>>> m_jobs;
    std::map<SubjectId, Entry> m_entries;
    uint64_t m_generation{};
};
void Upkeep(Actor& aActor);
void KeepIdlePackage(Actor& aActor);
} // namespace Coop::Native
