#pragma once

#include <NoCopyMove.h>
#include "ConnectionQuality.h"
#include <vector>

#include <cstdint>
#include <chrono>
#include <memory>
#include <optional>
#include <GameClock.h>
#include "ENetInterface.h"
#include "Link.h"

namespace Net
{
    struct Packet;
    struct Server
    {
        Server() noexcept;
        virtual ~Server();

        NO_COPY_MOVE(Server);

        bool Host(uint16_t aPort, uint32_t aTickRate, bool bEnableDualStackIP = true) noexcept;
        void Close() noexcept;

        void Update() noexcept;

        enum EDisconnectReason : int
        {
            Unknown,
            Quit,
            Kicked,
            Banned,
            BadConnection,
            TimedOut,
            SessionEnded
        };

        void SetDisconnectReason(EDisconnectReason aReason) noexcept { m_disconnectReason = aReason; }

        virtual void OnUpdate() = 0;
        virtual void OnConsume(const void* apData, uint32_t aSize, ConnectionId_t aConnectionId) = 0;
        virtual void OnConnection(ConnectionId_t aHandle) = 0;
        virtual void OnDisconnection(ConnectionId_t aConnectionId,
                                     EDisconnectReason aReason) = 0;

        void SendToAll(Packet* apPacket, EPacketFlags aPacketFlags = kReliable) noexcept;
        void Send(ConnectionId_t aConnectionId, Packet* apPacket, EPacketFlags aPacketFlags = kReliable) const noexcept;
        void Kick(ConnectionId_t aConnectionId) noexcept;

        [[nodiscard]] WireTotals GetWireTotals() const noexcept { return m_pLink ? m_pLink->Totals() : WireTotals{}; }
        [[nodiscard]] std::vector<ConnectionQuality> GetConnections() const noexcept;
        [[nodiscard]] uint16_t GetPort() const noexcept;
        [[nodiscard]] bool IsListening() const noexcept;
        [[nodiscard]] uint32_t GetClientCount() const noexcept;
        [[nodiscard]] uint32_t GetTickRate() const noexcept;
        [[nodiscard]] uint64_t GetTick() const noexcept;
        [[nodiscard]] bool IsAlive(ConnectionId_t aConnectionId) const noexcept;
        [[nodiscard]] std::optional<ConnectionQuality> GetConnectionQuality(ConnectionId_t aConnectionId) const noexcept;
        // The connection from a port on this machine (a tunnel's end, SteamService); 0 when none.
        [[nodiscard]] ConnectionId_t FindLocalConnection(uint16_t aPort) const noexcept;

    private:

        void Remove(ConnectionId_t aId) noexcept;

        void HandleMessage(const void* apData, uint32_t aSize, ConnectionId_t aConnectionId) noexcept;
        void HandleCompressedPayload(const void* apData, uint32_t aSize, ConnectionId_t aConnectionId) noexcept;

        void SynchronizeClientClocks(ConnectionId_t aSpecificConnection = 0) noexcept;

        EDisconnectReason m_disconnectReason{Quit};
        std::unique_ptr<Link> m_pLink;
        std::vector<ConnectionId_t> m_peers; // in the order they connected

        uint32_t m_tickRate;
        uint16_t m_port;
        GameClock::Point m_lastClockSyncTime{};
        GameClock::Point m_lastUpdateTime{};
        GameClock::Point m_currentTick{};
        std::chrono::milliseconds m_timeBetweenUpdates;
    };
}
