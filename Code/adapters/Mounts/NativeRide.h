#pragma once
#include <RefrInteraction.h>
#include <WorkerView.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Mounts/Riding.h>
#include <atomic>
#include <map>
#include <mutex>

namespace Coop::Native
{
struct RideFrame
{
    WorldId world{};
    uint64_t tick{};
    ActorLife player;
    std::map<SubjectId, RegisteredActor> actors;
    std::vector<ActorSource> horses;
    [[nodiscard]] const RegisteredActor* Find(ActorLife aBody) const;
    [[nodiscard]] const RegisteredActor* ByHandle(uint32_t aHandle) const;
    [[nodiscard]] const RegisteredActor* ByActor(const Actor* apActor) const;
};

using HeldInteraction = std::shared_ptr<RefrInteraction>;
[[nodiscard]] HeldInteraction HeldBy(const Actor* apActor);

struct RidePair;
struct NativeLink
{
    Interaction id;
    HeldInteraction native;
    HeldInteraction driver;
    std::unique_ptr<RidePair> references;
    RegisteredActor rider;
    RegisteredActor horse;
    bool soloSeat{};
    std::atomic<bool> pending;
    std::atomic<bool> started;
    std::atomic<bool> detached;
};

// A resolved call holds both references. The link has its own lifetime across a 3D replacement.
struct RidePair
{
    explicit RidePair(const RegisteredActor& aRider, const RegisteredActor& aHorse);
    [[nodiscard]] bool Matches(const NativeLink& aLink) const;
    Reference rider;
    Reference horse;
};

struct Installation;
extern thread_local const Interaction* g_attaching;
struct RideState
{
    RideInput input{};
    WorkerView<RideFrame> frame;
    WorldId world{}; // Frame thread only, even after the callback view is withdrawn.
    std::mutex lock;
    std::atomic<bool> closing;
    std::optional<RidePress> approach;
    std::map<RefrInteraction*, std::shared_ptr<NativeLink>> links;
    std::vector<std::shared_ptr<Installation>> seats;
    [[nodiscard]] std::shared_ptr<NativeLink> Find(RefrInteraction* apLink);
    [[nodiscard]] std::shared_ptr<NativeLink> Find(const Interaction& aLink);
    void Register(std::shared_ptr<NativeLink> aLink, uint64_t aSoloPress = 0);
    void Bindings(SeatView& aView, WorldId aWorld, ActorLife aRider, ActorLife aHorse);
    void Reap();
};

extern std::atomic<std::shared_ptr<RideState>> g_riding;
} // namespace Coop::Native
