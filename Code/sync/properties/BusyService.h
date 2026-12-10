#pragma once

#include <Values/ActionEvent.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

struct DisconnectedEvent;
struct NotifyBusy;
struct NotifyRemoveCharacter;

// One actor's busy entry of a kind, as set by the host (HostBusy); ids are session ids.
struct Busy
{
    uint8_t Kind{};
    uint32_t With{};
    uint32_t Starter{};
    uint64_t Tick{};
    ActionEvent Action{};

    bool operator==(const Busy&) const noexcept = default;
};

struct BusyChangedEvent
{
    uint32_t Actor{};
    Busy Entry{};
    bool Set{};
};

// Every game's view of who is busy with whom, per kind, as the host sets and clears it (HostBusy).
struct BusyService
{
    explicit BusyService(entt::dispatcher& aDispatcher) noexcept;

    ~BusyService() noexcept = default;
    NO_COPY_MOVE(BusyService);

    // aActor's entry of aKind as the host set it, null if none.
    [[nodiscard]] const Busy* Get(uint32_t aActor, uint8_t aKind) const noexcept;

private:
    using Key = std::pair<uint32_t, uint8_t>; // (actor, kind)

    void OnBusy(const NotifyBusy& acMessage) noexcept;
    void OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    entt::dispatcher& m_dispatcher;
    std::map<Key, Busy> m_entries;
    std::vector<entt::scoped_connection> m_connections;
};
