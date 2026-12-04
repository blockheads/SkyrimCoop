#include <chrono>
#include "Client.h"
#include "ENetInterface.h"
#include <cassert>
#include <Wire/Buffer.h>
#include <uv.h>
#include "Packet.h"
#include <snappy.h>
#include <spdlog/spdlog.h>
#include <cstring>

namespace Net
{
    Client::Client() noexcept
        : m_pHost(nullptr)
        , m_pPeer(nullptr)
        , m_connected(false)
    {
        ENetInterface::Acquire();

        // Create client host (no listening socket, just for outgoing connections)
        // enet_host_create(type, address, peerCount, channelLimit, incomingBandwidth, outgoingBandwidth)
        m_pHost = enet_host_create(
            ENET_ADDRESS_TYPE_ANY,  // Support both IPv4 and IPv6
            nullptr,                // No bind address (client mode)
            1,                      // Only 1 outgoing connection
            2,                      // 2 channels (0 = reliable, 1 = unreliable)
            0,                      // Unlimited incoming bandwidth
            0                       // Unlimited outgoing bandwidth
        );

        if (m_pHost == nullptr)
        {
            spdlog::critical("[SkyrimCoopNetworking] Failed to create ENet client host");
        }

        m_pLoop = malloc(sizeof(uv_loop_t));
        auto* pLoop = static_cast<uv_loop_t*>(m_pLoop);
        uv_loop_init(pLoop);
        pLoop->data = this;
    }

    Client::~Client()
    {
        Close();
        DropLeaving();

        if (m_pHost != nullptr)
        {
            enet_host_destroy(m_pHost);
            m_pHost = nullptr;
        }

        // A lookup still pending ends first: uv_loop_close fails with it, and its thread would later signal a freed loop.
        auto* pLoop = static_cast<uv_loop_t*>(m_pLoop);
        pLoop->data = nullptr;
        uv_run(pLoop, UV_RUN_DEFAULT);
        uv_loop_close(pLoop);
        free(m_pLoop);
        ENetInterface::Release();
    }

    Client::Client(Client&& aRhs) noexcept
        : m_pHost(nullptr)
        , m_pPeer(nullptr)
        , m_connected(false)
    {
        ENetInterface::Acquire();
        this->operator=(std::move(aRhs));
    }

    Client& Client::operator=(Client&& aRhs) noexcept
    {
        std::swap(m_pHost, aRhs.m_pHost);
        std::swap(m_pPeer, aRhs.m_pPeer);
        std::swap(m_pLeaving, aRhs.m_pLeaving);
        std::swap(m_connected, aRhs.m_connected);
        std::swap(m_clock, aRhs.m_clock);

        return *this;
    }

    bool Client::Connect(const std::string& acEndpoint) noexcept
    {
        static auto GetAddrInfoCallback = [](uv_getaddrinfo_t* apHandle, int aStatus, struct addrinfo* apResult)
        {
            ENetAddress address;
            bool valid = false;

            auto* pClient = static_cast<Client*>(apHandle->loop->data);
            if (!pClient) // the client is going (~Client)
            {
                uv_freeaddrinfo(apResult);
                free(apHandle);
                return;
            }
            pClient->m_pHandle = nullptr;

            if (aStatus == 0)
            {
                switch (apResult->ai_family)
                {
                case AF_INET:
                {
                    const auto port = ntohs(reinterpret_cast<sockaddr_in*>(apResult->ai_addr)->sin_port);
                    const auto ip = ntohl(reinterpret_cast<sockaddr_in*>(apResult->ai_addr)->sin_addr.s_addr);

                    address.type = ENET_ADDRESS_TYPE_IPV4;
                    address.host.v4[0] = (ip >> 24) & 0xFF;
                    address.host.v4[1] = (ip >> 16) & 0xFF;
                    address.host.v4[2] = (ip >> 8) & 0xFF;
                    address.host.v4[3] = ip & 0xFF;
                    address.port = port;
                    valid = true;
                } break;
                case AF_INET6:
                {
                    // enet6 supports IPv6
                    const auto port = ntohs(reinterpret_cast<sockaddr_in6*>(apResult->ai_addr)->sin6_port);
                    address.type = ENET_ADDRESS_TYPE_IPV6;
                    std::memcpy(&address.host.v6, &reinterpret_cast<sockaddr_in6*>(apResult->ai_addr)->sin6_addr, 16);
                    address.port = port;
                    valid = true;
                } break;
                }
            }

            uv_freeaddrinfo(apResult);
            free(apHandle);

            if(aStatus == UV_ECANCELED)
            {
                pClient->OnDisconnected(kAborted);
                return;
            }

            if (!valid)
            {
                pClient->OnDisconnected(kCannotResolve);
                return;
            }

            // enet6: Server typically binds IPv6 (dual-stack). Map IPv4 to IPv4-mapped IPv6.
            if (address.type == ENET_ADDRESS_TYPE_IPV4)
            {
                uint8_t v4[4];
                std::memcpy(v4, address.host.v4, 4);

                address.type = ENET_ADDRESS_TYPE_IPV6;
                std::memset(address.host.v6, 0, sizeof(address.host.v6));
                address.host.v6[5] = 0xFFFF;
                address.host.v6[6] = static_cast<uint16_t>((v4[0] << 8) | v4[1]);
                address.host.v6[7] = static_cast<uint16_t>((v4[2] << 8) | v4[3]);

                spdlog::debug("[SkyrimCoopNetworking] CLIENT: Mapped IPv4 to IPv4-mapped IPv6 for server connection");
            }

            // Connect to server
            pClient->m_pPeer = enet_host_connect(pClient->m_pHost, &address, 2, 0);
            if (pClient->m_pPeer == nullptr)
            {
                spdlog::error("[SkyrimCoopNetworking] CLIENT: Failed to create peer for connection");
                pClient->OnDisconnected(kLocalProblem);
            }
            else
            {
                spdlog::debug("[SkyrimCoopNetworking] CLIENT: Connecting to server...");
            }
        };

        DropLeaving();
        if (IsBusy())
            return false;

        const auto pos = acEndpoint.find_last_of(':');
        auto* pHandle = static_cast<uv_getaddrinfo_t*>(malloc(sizeof(uv_getaddrinfo_t)));

        std::string endpoint = acEndpoint;
        std::string serviceName = "10578";  // Default Skyrim Together port
        if(pos != std::string::npos)
        {
            serviceName = acEndpoint.c_str() + 1 + pos;
            endpoint = endpoint.substr(0, pos);
        }

        m_pHandle = pHandle;
        uv_getaddrinfo(static_cast<uv_loop_t*>(m_pLoop), pHandle, GetAddrInfoCallback, endpoint.c_str(), serviceName.c_str(), nullptr);

        return true;
    }

    bool Client::ConnectByIp(const std::string& acEndpoint) noexcept
    {
        DropLeaving();
        if (IsBusy())
            return false;

        ENetAddress address;

        const auto pos = acEndpoint.find_last_of(':');
        std::string ip = acEndpoint;
        uint16_t port = 10578;  // Default port

        if(pos != std::string::npos)
        {
            port = static_cast<uint16_t>(std::stoi(acEndpoint.substr(pos + 1)));
            ip = acEndpoint.substr(0, pos);
        }

        // Try to parse as IP address string (supports both IPv4 and IPv6)
        if (enet_address_set_host_ip(&address, ip.c_str()) != 0)
        {
            // If parsing as IP failed, try DNS resolution
            if (enet_address_set_host(&address, ENET_ADDRESS_TYPE_ANY, ip.c_str()) != 0)
            {
                spdlog::error("[SkyrimCoopNetworking] CLIENT: Failed to parse/resolve address: {}", ip);
                return false;
            }
        }

        // enet6: Server typically binds IPv6 (dual-stack). If the parsed address is IPv4,
        // convert it to an IPv4-mapped IPv6 address (::ffff:a.b.c.d) so the client's
        // socket can reach the IPv6 server.
        if (address.type == ENET_ADDRESS_TYPE_IPV4)
        {
            uint8_t v4[4];
            std::memcpy(v4, address.host.v4, 4);

            address.type = ENET_ADDRESS_TYPE_IPV6;
            std::memset(address.host.v6, 0, sizeof(address.host.v6));
            // IPv4-mapped IPv6: ::ffff:a.b.c.d
            // v6[5] = 0xFFFF (network byte order)
            address.host.v6[5] = 0xFFFF;
            // Pack IPv4 bytes into v6[6] and v6[7]
            address.host.v6[6] = static_cast<uint16_t>((v4[0] << 8) | v4[1]);
            address.host.v6[7] = static_cast<uint16_t>((v4[2] << 8) | v4[3]);

            spdlog::info("[SkyrimCoopNetworking] CLIENT: Mapped IPv4 {} to IPv4-mapped IPv6", ip);
        }

        address.port = port;

        m_pPeer = enet_host_connect(m_pHost, &address, 2, 0);
        if (m_pPeer == nullptr)
        {
            spdlog::error("[SkyrimCoopNetworking] CLIENT: Failed to create peer for connection");
            return false;
        }

        spdlog::info("[SkyrimCoopNetworking] CLIENT: Connecting to {}:{}", ip, port);
        return true;
    }

    // The host has one peer (enet_host_connect finds no free one while it is in use): a second connect would lose it.
    bool Client::IsBusy() const noexcept
    {
        if (m_pPeer == nullptr && m_pHandle == nullptr)
            return false;
        spdlog::warn("[SkyrimCoopNetworking] CLIENT: not connecting: {}", m_pPeer ? "already connected" : "already resolving");
        return true;
    }

    void Client::Close() noexcept
    {
        if (m_pPeer != nullptr)
        {
            // Its queued packets reach the host first (the leave's record), then the disconnect (Update ends it):
            // enet_peer_disconnect drops them here, and a disconnect arriving with them drops them on the host (enet's
            // handle_disconnect resets the queues).
            enet_peer_disconnect_later(m_pPeer, static_cast<enet_uint32>(kNormal));
            enet_host_flush(m_pHost);
            m_pLeaving = std::exchange(m_pPeer, nullptr);

            m_clock.Reset();
            m_connected = false;

            OnDisconnected(kAborted);
        }

        if(m_pHandle != nullptr)
        {
            uv_cancel(static_cast<uv_req_t*>(m_pHandle));
        }
    }

    void Client::DropLeaving() noexcept
    {
        if (m_pLeaving == nullptr)
            return;
        enet_peer_disconnect_now(m_pLeaving, static_cast<enet_uint32>(kNormal));
        m_pLeaving = nullptr;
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

        // Process DNS resolution
        uv_run(static_cast<uv_loop_t*>(m_pLoop), UV_RUN_NOWAIT);

        // Process ENet events
        ENetEvent event;
        while (enet_host_service(m_pHost, &event, 0) > 0)
        {
            if (event.peer && event.peer == m_pLeaving)
            {
                if (event.type == ENET_EVENT_TYPE_RECEIVE)
                    enet_packet_destroy(event.packet);
                else if (event.type == ENET_EVENT_TYPE_DISCONNECT || event.type == ENET_EVENT_TYPE_DISCONNECT_TIMEOUT)
                    m_pLeaving = nullptr;
                continue;
            }
            switch (event.type)
            {
            case ENET_EVENT_TYPE_CONNECT:
                spdlog::info("[SkyrimCoopNetworking] CLIENT: Connection established, waiting for clock sync");
                // Don't call OnConnected() yet - wait for clock sync in HandleServerTime()
                break;

            case ENET_EVENT_TYPE_RECEIVE:
                m_currentFrame.RecvBytes += static_cast<uint32_t>(event.packet->dataLength);
                m_currentFrame.UncompressedRecvBytes += static_cast<uint32_t>(event.packet->dataLength);

                HandleMessage(event.packet->data, static_cast<uint32_t>(event.packet->dataLength));

                enet_packet_destroy(event.packet);
                break;

            // The server stopped answering (its game crashed or quit without a word): enet6 reports a
            // timeout apart.
            case ENET_EVENT_TYPE_DISCONNECT:
            case ENET_EVENT_TYPE_DISCONNECT_TIMEOUT:
            {
                spdlog::info("[SkyrimCoopNetworking] CLIENT: {} (reason: {})", event.type == ENET_EVENT_TYPE_DISCONNECT_TIMEOUT ? "Timed out" : "Disconnected", event.data);

                m_pPeer = nullptr;
                m_clock.Reset();
                m_connected = false;

                // The server's code (Server::EDisconnectReason): 1 its game closed, 2 kicked, 3 banned, 6 the host ended the session.
                EDisconnectReason reason = kNormal;
                switch (event.data)
                {
                case 0:
                case 1: reason = kNormal; break;
                case 2:
                case 3: reason = kKicked; break;
                case 6: reason = kHostLeft; break;
                default: reason = kTimeout; break;
                }
                if (event.type == ENET_EVENT_TYPE_DISCONNECT_TIMEOUT)
                    reason = kTimeout;

                OnDisconnected(reason);
                break;
            }

            case ENET_EVENT_TYPE_NONE:
                break;
            }
        }

        OnUpdate();
    }

    void Client::Send(Packet* apPacket, const EPacketFlags acPacketFlags) const noexcept
    {
        if (m_pPeer == nullptr)
            return;

        m_currentFrame.UncompressedSentBytes += apPacket->m_size;

        // Apply snappy compression for payload packets
        if (apPacket->m_pData[0] == kPayload)
        {
            std::string data;
            snappy::Compress(apPacket->GetData(), apPacket->GetSize(), &data);

            if (data.size() < apPacket->GetSize())
            {
                apPacket->m_pData[0] = kCompressedPayload;
                std::copy(std::begin(data), std::end(data), apPacket->GetData());
                apPacket->m_size = (data.size() + 1) & 0xFFFFFFFF;
            }
        }

        m_currentFrame.SentBytes += apPacket->m_size;

        // Map packet flags to ENet flags
        enet_uint32 flags = 0;
        uint8_t channel = 0;

        switch (acPacketFlags)
        {
        case kReliable:
        case kReliableNoNagle:
            flags = ENET_PACKET_FLAG_RELIABLE;
            channel = 0;  // Reliable channel
            break;
        case kUnreliable:
        case kUnreliableNoDelay:
            flags = 0;  // Unreliable
            channel = 1;  // Unreliable channel
            break;
        }

        ENetPacket* packet = enet_packet_create(apPacket->m_pData, apPacket->m_size, flags);
        if (packet == nullptr)
        {
            spdlog::error("[SkyrimCoopNetworking] CLIENT: Failed to create packet");
            return;
        }

        if (enet_peer_send(m_pPeer, channel, packet) < 0)
        {
            spdlog::error("[SkyrimCoopNetworking] CLIENT: Failed to send packet");
            enet_packet_destroy(packet);
            return;
        }

        // Flush immediately for NoDelay packets
        if (acPacketFlags == kUnreliableNoDelay || acPacketFlags == kReliableNoNagle)
        {
            enet_host_flush(m_pHost);
        }
    }

    bool Client::IsConnected() const noexcept
    {
        return m_pPeer != nullptr && m_connected && m_clock.IsSynchronized();
    }

    std::optional<ConnectionQuality> Client::GetConnectionQuality() const noexcept
    {
        if (!m_pPeer || m_pPeer->state != ENET_PEER_STATE_CONNECTED)
            return std::nullopt;
        return ReadQuality(0, *m_pPeer);
    }

    uint32_t Client::GetRoundTripTime() const noexcept
    {
        if (m_pPeer == nullptr)
            return 0;

        return m_pPeer->roundTripTime;
    }

    Client::Statistics Client::GetStatistics() const noexcept
    {
        return m_previousFrame;
    }

    const SynchronizedClock& Client::GetClock() const noexcept
    {
        return m_clock;
    }

    void Client::HandleMessage(const void* apData, uint32_t aSize) noexcept
    {
        if (aSize == 0)
            return;

        auto pData = static_cast<const uint8_t*>(apData);

        const auto cOpcode = pData[0];

        pData += 1;
        aSize -= 1;

        switch (cOpcode)
        {
        case kPayload:
            OnConsume(pData, aSize);
            break;
        case kServerTime:
            HandleServerTime(pData, aSize);
            break;
        case kCompressedPayload:
            HandleCompressedPayload(pData, aSize);
            break;
        default:
            spdlog::warn("[SkyrimCoopNetworking] CLIENT: Unknown opcode: {}", cOpcode);
            break;
        }
    }

    void Client::HandleServerTime(const void* apData, uint32_t aSize) noexcept
    {
        if (aSize < 8)
            return;

        // Read server timestamp (big-endian uint64_t)
        uint64_t serverTime = 0;
        const auto* bytes = static_cast<const uint8_t*>(apData);
        for (int i = 0; i < 8; ++i)
        {
            serverTime = (serverTime << 8) | bytes[i];
        }

        const auto cWasSynchronized = GetClock().IsSynchronized();

        m_clock.Synchronize(serverTime, GetRoundTripTime());

        // Only call OnConnected() once when we first get synchronized
        if (!cWasSynchronized && GetClock().IsSynchronized())
        {
            m_connected = true;
            OnConnected();
        }
    }

    void Client::HandleCompressedPayload(const void* apData, uint32_t aSize) noexcept
    {
        std::string data;
        if (!Uncompress(apData, aSize, data))
        {
            spdlog::warn("[SkyrimCoopNetworking] CLIENT: dropped a broken or oversized compressed packet");
            return;
        }

        m_currentFrame.UncompressedRecvBytes -= aSize;
        m_currentFrame.UncompressedRecvBytes += data.size() & 0xFFFFFFFF;

        if (!data.empty()) [[likely]]
        {
            OnConsume(data.data(), data.size() & 0xFFFFFFFF);
        }
    }

    void ShutdownNetworkWorkers() noexcept
    {
        uv_library_shutdown();
    }
}
