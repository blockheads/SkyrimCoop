#include "Server.h"
#include "ENetInterface.h"
#include <PartySize.h>
#include <GameClock.h>
#include "Link.h"
#include <algorithm>
#include <Wire/Buffer.h>

#include <cassert>
#include "Packet.h"
#include <bit>
#include <spdlog/spdlog.h>

using namespace std::chrono;

namespace Net
{
    std::vector<ConnectionQuality> Server::GetConnections() const noexcept
    {
        std::vector<ConnectionQuality> connections;
        for (const auto cId : m_peers)
            if (const auto cQuality = m_pLink ? m_pLink->Quality(cId) : std::nullopt)
                connections.push_back(*cQuality);
        return connections;
    }

    Server::Server() noexcept
        : m_timeBetweenUpdates(100ms)
    {
        ENetInterface::Acquire();
    }

    Server::~Server()
    {
        Close();
        ENetInterface::Release();
    }

    bool Server::Host(const uint16_t aPort, uint32_t aTickRate, bool bEnableDualStackIP) noexcept
    {
        Close();

        m_pLink = MakeLink();
        if (!m_pLink->Listen(aPort, bEnableDualStackIP, kMaxPartyPlayers)) // a Steam lobby's most (PartySize.h)
        {
            m_pLink.reset();
            spdlog::error("[SkyrimCoopNetworking] SERVER: Failed to create host on port {}", aPort);
            return false;
        }

        m_port = aPort;

        if (m_tickRate == 0 && aTickRate == 0)
        {
            aTickRate = 10;
        }
        // If we pass 0, reuse the previously used tick rate
        else if (aTickRate == 0)
        {
            aTickRate = m_tickRate;
        }

        m_tickRate = aTickRate;

        // update time in MS
        m_timeBetweenUpdates = 1000ms / m_tickRate;

        spdlog::info("[SkyrimCoopNetworking] SERVER: Listening on port {} (tick rate: {} Hz)", aPort, m_tickRate);
        return IsListening();
    }

    void Server::Close() noexcept
    {
        if (m_pLink)
        {
            for (const auto cId : m_peers)
                m_pLink->Disconnect(cId, static_cast<uint32_t>(m_disconnectReason));

            // Sends the disconnects now, without waiting on the game's frame for an answer.
            m_pLink->Flush();

            m_peers.clear();
            m_pLink.reset();
            m_port = 0;
        }
    }

    void Server::Update() noexcept
    {
        m_currentTick = GameClock::Now();

        LinkEvent event;
        while (m_pLink && m_pLink->Poll(event))
        {
            const ConnectionId_t connectionId = event.Connection;
            switch (event.Type)
            {
            case LinkEvent::Kind::kConnect:
            {
                m_peers.push_back(connectionId);

                spdlog::info("[SkyrimCoopNetworking] SERVER: Client {} connected", connectionId);

                // Send initial clock sync
                SynchronizeClientClocks(connectionId);

                OnConnection(connectionId);
                break;
            }

            case LinkEvent::Kind::kReceive:
                HandleMessage(event.Data, connectionId);
                break;

            // A game that stopped answering (crashed, killed, lost) times out: its connection is free for the next
            // one right after.
            case LinkEvent::Kind::kDisconnect:
            case LinkEvent::Kind::kTimeout:
            {
                const bool cTimedOut = event.Type == LinkEvent::Kind::kTimeout;
                spdlog::info("[SkyrimCoopNetworking] SERVER: Client {} {} (reason: {})", connectionId,
                             cTimedOut ? "timed out" : "disconnected", event.Code);

                // A kick has already removed it and said so.
                if (!IsAlive(connectionId))
                    break;
                Remove(connectionId);

                // Map the disconnect code to EDisconnectReason
                EDisconnectReason reason = Quit;
                switch (event.Code)
                {
                case 0: reason = Quit; break;
                case 1: reason = Kicked; break;
                case 2: reason = Banned; break;
                default: reason = TimedOut; break;
                }
                if (cTimedOut)
                    reason = TimedOut;

                OnDisconnection(connectionId, reason);
                break;
            }
            }
        }

        // Sync clocks every 10 seconds
        if (m_currentTick - m_lastClockSyncTime >= 10s)
        {
            m_lastClockSyncTime = m_currentTick;
            SynchronizeClientClocks();
        }

        if (m_currentTick - m_lastUpdateTime >= m_timeBetweenUpdates)
        {
            m_lastUpdateTime = m_currentTick;
            OnUpdate();
        }
    }

    void Server::Send(const ConnectionId_t aConnectionId, Packet* apPacket, EPacketFlags aPacketFlags) const noexcept
    {
        if (!IsAlive(aConnectionId))
            return;

        const auto cBytes = apPacket->Compress();
        const bool cReliable = aPacketFlags == kReliable || aPacketFlags == kReliableNoNagle;
        if (!m_pLink->Send(aConnectionId, cBytes.data(), static_cast<uint32_t>(cBytes.size()), cReliable))
        {
            spdlog::error("[SkyrimCoopNetworking] SERVER: Failed to send packet to client {}", aConnectionId);
            return;
        }

        // Flush immediately for NoDelay packets
        if (aPacketFlags == kUnreliableNoDelay || aPacketFlags == kReliableNoNagle)
            m_pLink->Flush();
    }

    void Server::Kick(const ConnectionId_t aConnectionId) noexcept
    {
        if (!IsAlive(aConnectionId))
            return;

        spdlog::info("[SkyrimCoopNetworking] SERVER: Kicking client {}", aConnectionId);

        // Once what is queued for it is delivered (a refusal says why): an immediate disconnect drops it.
        m_pLink->Disconnect(aConnectionId, static_cast<uint32_t>(EDisconnectReason::Kicked), true);
        m_pLink->Flush();

        Remove(aConnectionId);
        OnDisconnection(aConnectionId, EDisconnectReason::Kicked);
    }

    uint16_t Server::GetPort() const noexcept
    {
        return m_port;
    }

    bool Server::IsListening() const noexcept
    {
        return m_pLink != nullptr;
    }

    uint32_t Server::GetClientCount() const noexcept
    {
        return m_peers.size() & 0xFFFFFFFF;
    }

    uint64_t Server::GetTick() const noexcept
    {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(m_currentTick.time_since_epoch()).count());
    }

    bool Server::IsAlive(ConnectionId_t aConnectionId) const noexcept
    {
        return std::ranges::find(m_peers, aConnectionId) != m_peers.end();
    }

    std::optional<ConnectionQuality> Server::GetConnectionQuality(ConnectionId_t aConnectionId) const noexcept
    {
        return m_pLink && IsAlive(aConnectionId) ? m_pLink->Quality(aConnectionId) : std::nullopt;
    }

    ConnectionId_t Server::FindLocalConnection(uint16_t aPort) const noexcept
    {
        for (const auto cId : m_peers)
            if (m_pLink->PeerPort(cId) == aPort)
                return cId;
        return 0;
    }

    void Server::Remove(const ConnectionId_t aId) noexcept
    {
        std::erase(m_peers, aId);
    }

    void Server::HandleMessage(std::span<const uint8_t> aBytes, const ConnectionId_t aConnectionId) noexcept
    {
        if (aBytes.empty())
            return;

        const auto cBody = aBytes.subspan(1);
        switch (aBytes.front())
        {
        case kPayload:
            OnConsume(cBody, aConnectionId);
            break;
        case kCompressedPayload:
            HandleCompressedPayload(cBody, aConnectionId);
            break;
        default:
            spdlog::warn("[SkyrimCoopNetworking] SERVER: Unknown opcode from client {}: {}", aConnectionId, aBytes.front());
            break;
        }
    }

    void Server::HandleCompressedPayload(std::span<const uint8_t> aBytes, ConnectionId_t aConnectionId) noexcept
    {
        std::vector<uint8_t> data;
        if (!Uncompress(aBytes.data(), aBytes.size(), data))
        {
            spdlog::warn("[SkyrimCoopNetworking] SERVER: dropped a broken or oversized compressed packet from {}", aConnectionId);
            return;
        }

        if (!data.empty())
        {
            OnConsume(data, aConnectionId);
        }
    }

    void Server::SynchronizeClientClocks(const ConnectionId_t aSpecificConnection) noexcept
    {
        const auto time = GetTick();

        Wire::Buffer buffer(512);
        Wire::Buffer::Writer writer(&buffer);
        writer.WriteBits(kServerTime, 8);

        // Write big-endian uint64_t
        writer.WriteBits((time >> 56) & 0xFF, 8);
        writer.WriteBits((time >> 48) & 0xFF, 8);
        writer.WriteBits((time >> 40) & 0xFF, 8);
        writer.WriteBits((time >> 32) & 0xFF, 8);
        writer.WriteBits((time >> 24) & 0xFF, 8);
        writer.WriteBits((time >> 16) & 0xFF, 8);
        writer.WriteBits((time >> 8) & 0xFF, 8);
        writer.WriteBits(time & 0xFF, 8);

        if (!m_pLink)
            return;
        // The first goes reliably, the periodic ones unreliably to everyone.
        if (aSpecificConnection != 0)
        {
            if (IsAlive(aSpecificConnection))
                m_pLink->Send(aSpecificConnection, buffer.GetData(), writer.Size() & 0xFFFFFFFF, true);
        }
        else
            for (const auto cId : m_peers)
                m_pLink->Send(cId, buffer.GetData(), writer.Size() & 0xFFFFFFFF, false);
        m_pLink->Flush();
    }
}
