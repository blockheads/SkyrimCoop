#include <chrono>
#include "Client.h"

#include <charconv>
#include "ENetInterface.h"
#include <cassert>
#include <Wire/Buffer.h>
#include "Packet.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <array>
#include <memory>
#include <string_view>

namespace Net
{
    Client::Client() noexcept
        : m_pLink(MakeLink())
    {
        ENetInterface::Acquire();

        if (!m_pLink->Open(kPeers))
        {
            spdlog::critical("[SkyrimCoopNetworking] Failed to create ENet client host");
        }
    }

    Client::~Client()
    {
        Abort(); // not Close: a derived game is gone by now, its OnDisconnected with it
        DropLeaving();
        m_pLink.reset();
        ENetInterface::Release();
    }

    bool Client::Connect(const std::string& acEndpoint) noexcept
    {
        if (IsBusy())
            return false;

        ENetAddress address;

        const auto pos = acEndpoint.find_last_of(':');
        std::string ip = acEndpoint;
        uint16_t port = 10578;  // Default port

        if(pos != std::string::npos)
        {
            // Without throwing (noexcept): an empty, nonnumeric or out-of-range port is refused.
            const std::string_view cPort = std::string_view(acEndpoint).substr(pos + 1);
            const char* cpFirst = std::to_address(cPort.begin());
            const char* cpLast = std::to_address(cPort.end());
            const auto [cpEnd, cError] = std::from_chars(cpFirst, cpLast, port);
            if (cpFirst == cpLast || cError != std::errc{} || cpEnd != cpLast)
            {
                spdlog::error("[SkyrimCoopNetworking] CLIENT: Bad port in {}", acEndpoint);
                return false;
            }
            ip = acEndpoint.substr(0, pos);
        }

        // An address literal only (IPv4 or IPv6): a name's lookup would block the game thread.
        if (enet_address_set_host_ip(&address, ip.c_str()) != 0)
        {
            spdlog::error("[SkyrimCoopNetworking] CLIENT: Not an address: {}", ip);
            return false;
        }

        // enet6: Server typically binds IPv6 (dual-stack). If the parsed address is IPv4,
        // convert it to an IPv4-mapped IPv6 address (::ffff:a.b.c.d) so the client's
        // socket can reach the IPv6 server.
        if (address.type == ENET_ADDRESS_TYPE_IPV4)
        {
            std::array<uint8_t, 4> v4{};
            std::ranges::copy(address.host.v4, v4.begin());

            // IPv4-mapped IPv6, ::ffff:a.b.c.d, in network byte order.
            const std::array<uint16_t, 8> cMapped{0, 0, 0, 0, 0, 0xFFFF, static_cast<uint16_t>((v4[0] << 8) | v4[1]),
                                                   static_cast<uint16_t>((v4[2] << 8) | v4[3])};
            address.type = ENET_ADDRESS_TYPE_IPV6;
            std::ranges::copy(cMapped, std::begin(address.host.v6));

            spdlog::info("[SkyrimCoopNetworking] CLIENT: Mapped IPv4 {} to IPv4-mapped IPv6", ip);
        }

        address.port = port;

        m_peer = m_pLink->Connect(address);
        if (m_peer == 0)
        {
            spdlog::error("[SkyrimCoopNetworking] CLIENT: Failed to create peer for connection");
            return false;
        }

        spdlog::info("[SkyrimCoopNetworking] CLIENT: Connecting to {}:{}", ip, port);
        return true;
    }

    // One connection at a time; the other peers are left ones', still disconnecting.
    bool Client::IsBusy() const noexcept
    {
        if (m_peer == 0)
            return false;
        spdlog::warn("[SkyrimCoopNetworking] CLIENT: not connecting: already connected");
        return true;
    }

    void Client::Close() noexcept
    {
        if (Abort())
            OnDisconnected(kAborted);
    }

    bool Client::Abort() noexcept
    {
        if (m_peer == 0)
            return false;
        // Queued packets (the leave's record) reach the host before the disconnect, which Update ends: a plain
        // enet_peer_disconnect drops them on both sides (player-save-state.md, "Hands").
        m_pLink->Disconnect(m_peer, static_cast<uint32_t>(kNormal), true);
        m_pLink->Flush();
        // A handshake not done ends at once, its peer reset and free (enet_peer_disconnect on a CONNECTING peer).
        if (m_up)
        {
            DropLeaving(kPeers - 2); // a peer stays free for the next connect
            m_leaving.push_back(m_peer);
        }
        m_peer = 0;
        m_up = false;

        m_clock.Reset();
        m_connected = false;
        return true;
    }

    void Client::DropLeaving(size_t aKeep) noexcept
    {
        while (m_leaving.size() > aKeep)
        {
            const ConnectionId_t cOldest = m_leaving.front();
            m_leaving.erase(m_leaving.begin());
            m_pLink->Disconnect(cOldest, static_cast<uint32_t>(kNormal));
            m_pLink->Flush();
            m_pLink->Reset(cOldest);
        }
    }

    void Client::Update() noexcept
    {
        m_clock.Update();

        if (m_clock.GetCurrentTick() - m_lastStatisticsPoint >= 1000)
        {
            m_lastStatisticsPoint = m_clock.GetCurrentTick();
            m_previousFrame = m_currentFrame;
            m_currentFrame = {};
        }

        LinkEvent event;
        while (m_pLink->Poll(event))
        {
            if (const auto cLeft = std::ranges::find(m_leaving, event.Connection); cLeft != m_leaving.end())
            {
                if (event.Type == LinkEvent::Kind::kDisconnect || event.Type == LinkEvent::Kind::kTimeout)
                    m_leaving.erase(cLeft);
                continue;
            }
            switch (event.Type)
            {
            case LinkEvent::Kind::kConnect:
                m_up = true;
                spdlog::info("[SkyrimCoopNetworking] CLIENT: Connection established, waiting for clock sync");
                // Don't call OnConnected() yet - wait for clock sync in HandleServerTime()
                break;

            case LinkEvent::Kind::kReceive:
                m_currentFrame.RecvBytes += static_cast<uint32_t>(event.Data.size());
                m_currentFrame.UncompressedRecvBytes += static_cast<uint32_t>(event.Data.size());

                HandleMessage(event.Data);
                break;

            // The server stopped answering (its game crashed or quit without a word): reported apart as a timeout.
            case LinkEvent::Kind::kDisconnect:
            case LinkEvent::Kind::kTimeout:
            {
                const bool cTimedOut = event.Type == LinkEvent::Kind::kTimeout;
                spdlog::info("[SkyrimCoopNetworking] CLIENT: {} (reason: {})", cTimedOut ? "Timed out" : "Disconnected", event.Code);

                m_peer = 0;
                m_up = false;
                m_clock.Reset();
                m_connected = false;

                // The server's code (Server::EDisconnectReason): 1 its game closed, 2 kicked, 3 banned, 6 the host ended the session.
                EDisconnectReason reason = kNormal;
                switch (event.Code)
                {
                case 0:
                case 1: reason = kNormal; break;
                case 2:
                case 3: reason = kKicked; break;
                case 6: reason = kHostLeft; break;
                default: reason = kTimeout; break;
                }
                if (cTimedOut)
                    reason = kTimeout;

                OnDisconnected(reason);
                break;
            }
            }
        }

        OnUpdate();
    }

    void Client::Send(Packet* apPacket, const EPacketFlags acPacketFlags) const noexcept
    {
        if (m_peer == 0)
            return;

        m_currentFrame.UncompressedSentBytes += static_cast<uint32_t>(apPacket->Bytes.size());
        const auto cBytes = apPacket->Compress();
        m_currentFrame.SentBytes += static_cast<uint32_t>(cBytes.size());

        const bool cReliable = acPacketFlags == kReliable || acPacketFlags == kReliableNoNagle;
        if (!m_pLink->Send(m_peer, cBytes.data(), static_cast<uint32_t>(cBytes.size()), cReliable))
        {
            spdlog::error("[SkyrimCoopNetworking] CLIENT: Failed to send packet");
            return;
        }

        // Flush immediately for NoDelay packets
        if (acPacketFlags == kUnreliableNoDelay || acPacketFlags == kReliableNoNagle)
            m_pLink->Flush();
    }

    bool Client::IsConnected() const noexcept
    {
        return m_peer != 0 && m_connected && m_clock.IsSynchronized();
    }

    std::optional<ConnectionQuality> Client::GetConnectionQuality() const noexcept
    {
        if (m_peer == 0)
            return std::nullopt;
        auto quality = m_pLink->Quality(m_peer);
        if (quality)
            quality->Connection = 0;
        return quality;
    }

    uint32_t Client::GetRoundTripTime() const noexcept
    {
        const auto cQuality = GetConnectionQuality();
        return cQuality ? cQuality->RoundTripMs : 0;
    }

    Client::Statistics Client::GetStatistics() const noexcept
    {
        return m_previousFrame;
    }

    const SynchronizedClock& Client::GetClock() const noexcept
    {
        return m_clock;
    }

    void Client::HandleMessage(std::span<const uint8_t> aBytes) noexcept
    {
        if (aBytes.empty())
            return;

        const auto cOpcode = aBytes.front();
        const auto cBody = aBytes.subspan(1);

        switch (cOpcode)
        {
        case kPayload:
            OnConsume(cBody);
            break;
        case kServerTime:
            HandleServerTime(cBody);
            break;
        case kCompressedPayload:
            HandleCompressedPayload(cBody);
            break;
        default:
            spdlog::warn("[SkyrimCoopNetworking] CLIENT: Unknown opcode: {}", cOpcode);
            break;
        }
    }

    void Client::HandleServerTime(std::span<const uint8_t> aBytes) noexcept
    {
        if (aBytes.size() < 8)
            return;

        // Read server timestamp (big-endian uint64_t)
        uint64_t serverTime = 0;
        for (const uint8_t cByte : aBytes.first(8))
            serverTime = (serverTime << 8) | cByte;

        const auto cWasSynchronized = GetClock().IsSynchronized();

        m_clock.Synchronize(serverTime, GetRoundTripTime());

        // Only call OnConnected() once when we first get synchronized
        if (!cWasSynchronized && GetClock().IsSynchronized())
        {
            m_connected = true;
            OnConnected();
        }
    }

    void Client::HandleCompressedPayload(std::span<const uint8_t> aBytes) noexcept
    {
        std::vector<uint8_t> data;
        if (!Uncompress(aBytes.data(), aBytes.size(), data))
        {
            spdlog::warn("[SkyrimCoopNetworking] CLIENT: dropped a broken or oversized compressed packet");
            return;
        }

        m_currentFrame.UncompressedRecvBytes -= static_cast<uint32_t>(aBytes.size());
        m_currentFrame.UncompressedRecvBytes += static_cast<uint32_t>(data.size());

        if (!data.empty()) [[likely]]
        {
            OnConsume(data);
        }
    }
}
