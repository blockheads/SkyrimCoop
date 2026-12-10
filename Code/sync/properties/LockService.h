#pragma once

#include <Values/ActionEvent.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <unordered_map>
#include <vector>

struct DisconnectedEvent;
struct NotifyLock;
struct NotifyRemoveCharacter;

// One actor's busy entry of a kind, as set by the host (HostLocks); ids are session ids.
struct ActorLock
{
    uint8_t Kind{};
    uint32_t With{};
    uint32_t Starter{};
    uint64_t Tick{};
    ActionEvent Action{};

    bool operator==(const ActorLock&) const noexcept = default;
};

struct LockChangedEvent
{
    uint32_t Actor{};
    ActorLock Entry{};
    bool Set{};
};

// Every game's view of who is busy with whom, per kind, as the host sets and clears it (HostLocks).
struct LockService
{
    explicit LockService(entt::dispatcher& aDispatcher) noexcept;

    ~LockService() noexcept = default;
    NO_COPY_MOVE(LockService);

    // aActor's active lock of aKind, or null.
    [[nodiscard]] const ActorLock* Get(uint32_t aActor, uint8_t aKind) const noexcept;
    // aActor's active lock of aKind when aActor is its Starter, or null.
    [[nodiscard]] const ActorLock* Started(uint32_t aActor, uint8_t aKind) const noexcept;

private:
    void OnLock(const NotifyLock& acMessage) noexcept;
    void OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    entt::dispatcher& m_dispatcher;
    std::unordered_map<uint32_t, ActorLock> m_entries; // actor session id -> its one active lock
    std::vector<entt::scoped_connection> m_connections;
};
