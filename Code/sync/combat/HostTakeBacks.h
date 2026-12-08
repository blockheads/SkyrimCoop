#pragma once

#include <core/Listen.h>
#include <Structs/CharacterMessages.h>
#include <Structs/ActorWhereabouts.h>

#include <NoCopyMove.h>

#include <functional>
#include <vector>

struct UpdateEvent;
struct World;

// The host's game takes back a claimed actor given back (HostClaims): after its copy's replay, placed where its holder
// left it (one-simulator.md, "One claim for every actor"). One that died there died as its holder's, already heard.
struct HostTakeBacks
{
    // aTaken: the host's rules hear it (HostAuthority::ActorTaken).
    HostTakeBacks(World& aWorld, entt::dispatcher& aDispatcher, std::function<void(uint32_t)> aTaken) noexcept;

    ~HostTakeBacks() noexcept = default;
    NO_COPY_MOVE(HostTakeBacks);

    void Update(const UpdateEvent&) noexcept;

private:
    void OnGiveBack(const NotifyActorGiveBack& acMessage) noexcept;

    struct TakeBack
    {
        uint32_t SessionId{};
        uint64_t Tick{};
        ActorWhereabouts Whereabouts{};
        uint64_t StalledAt{}; // by then even if its copy's stream stopped short of Tick
    };
    [[nodiscard]] bool Take(const TakeBack& acTakeBack) noexcept;

    World& m_world;
    std::function<void(uint32_t)> m_taken;
    std::vector<TakeBack> m_takeBacks;
    std::vector<entt::scoped_connection> m_connections;
};
