#pragma once

#include <Values/ActionEvent.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <map>
#include <utility>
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

    // aActor's entry of aKind as the host set it, null if none.
    [[nodiscard]] const ActorLock* Get(uint32_t aActor, uint8_t aKind) const noexcept;

private:
    using Key = std::pair<uint32_t, uint8_t>; // (actor, kind)

    void OnLock(const NotifyLock& acMessage) noexcept;
    void OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    entt::dispatcher& m_dispatcher;
    std::map<Key, ActorLock> m_entries;
    std::vector<entt::scoped_connection> m_connections;
};
