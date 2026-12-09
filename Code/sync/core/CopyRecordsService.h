#pragma once

#include <core/Listen.h>
#include <Messages/CharacterMessages.h>
#include <core/CopyRecords.h>

#include <NoCopyMove.h>

#include <memory>

struct World;
struct TransportService;
struct DisconnectedEvent;
struct NotifyCharacterSpawn;
struct NotifyRemoveCharacter;
struct UpdateEvent;

/**
 * @brief The copy records' messages (docs/design/one-simulator.md, piece 1): an owner's declared part goes to the
 * host, the other games' parts and each spawn's record come in, and an asked part goes out again. And every row's
 * trigger: read every frame, or on its event, while connected.
 */
struct CopyRecordsService
{
    CopyRecordsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, CopyRecords& aRecords) noexcept;
    ~CopyRecordsService() noexcept;

    NO_COPY_MOVE(CopyRecordsService);

    // A copy's part looks wrong: its owner sends it again (R3).
    void Ask(uint32_t aId, RecordKind aKind) const noexcept;

private:
    void OnNotifyRecord(const NotifyRecord& acMessage) noexcept;
    void OnNotifyRecordAsk(const NotifyRecordAsk& acMessage) noexcept;
    void OnCharacterSpawn(const NotifyCharacterSpawn& acMessage) noexcept;
    void OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    // A row's event named aFormId: read if it is this game's.
    void OnChanged(RecordKind aKind, uint32_t aFormId) noexcept;

    World& m_world;
    TransportService& m_transport;
    CopyRecords& m_records;
    // The rows' events' handlers, where their connections point.
    std::vector<std::unique_ptr<Row::Changed_t>> m_changed;
    std::vector<entt::scoped_connection> m_connections;
};
