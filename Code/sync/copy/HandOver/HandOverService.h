#pragma once

#include <core/Listen.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <vector>

struct NotifyHold;
struct NotifyHoldEnd;
struct TransportService;
struct World;

// A hold's taken members change games, the same on every game (docs/design/hold-parts.md): the holder's game simulates
// them while it is held, the host's again as it ends; every other game's copy follows its new owner.
struct HandOverService
{
    HandOverService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;

    ~HandOverService() noexcept = default;
    NO_COPY_MOVE(HandOverService);

private:
    void OnHold(const NotifyHold& acMessage) noexcept;
    void OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept;
    // The actor is this game's from here (aMine), or another's. False: this game cannot simulate it (gone since, a
    // player's summon).
    [[nodiscard]] bool Follow(uint32_t aSessionId, bool aMine, bool aForHold) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::vector<entt::scoped_connection> m_connections;
};
