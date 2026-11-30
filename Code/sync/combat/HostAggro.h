#pragma once
#include <core/Listen.h>
#include <NoCopyMove.h>
#include <combat/PartyThreat.h>
#include <functional>
#include <unordered_set>

struct World;
struct ActorDamagedEvent;
struct FinePaidEvent;
struct UpdateEvent;
class IActorBridge;

struct HostAggro
{
    HostAggro(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActors,
              std::function<void(const PartyThreat::State&)> aPublish) noexcept;
    ~HostAggro() noexcept;
    NO_COPY_MOVE(HostAggro);
    void Update(const UpdateEvent&) noexcept;

  private:
    void OnDamage(const ActorDamagedEvent&) noexcept;
    void OnFinePaid(const FinePaidEvent&) noexcept;
    void Clear() noexcept;
    World& m_world;
    IActorBridge& m_actors;
    PartyThreat::State m_state;
    std::unordered_set<uint32_t> m_fined; // a paid fine ended their party fight: none until they leave combat
    std::function<void(const PartyThreat::State&)> m_publish;
    std::vector<entt::scoped_connection> m_connections;
};
