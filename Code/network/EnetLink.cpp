#include "Link.h"
#include "LoopbackPort.h"
#include "Silence.h"

#include <NoCopyMove.h>

#include <atomic>
#include <spdlog/spdlog.h>

namespace Net
{
namespace
{
// Channel 0 reliable, 1 unreliable.
constexpr size_t kChannels = 2;

// A connection is enet's peer, its address as the id (enet's C API).
ENetPeer* PeerOf(ConnectionId_t aConnection) noexcept
{
    return reinterpret_cast<ENetPeer*>(aConnection); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}
ConnectionId_t IdOf(const ENetPeer* apPeer) noexcept
{
    return reinterpret_cast<ConnectionId_t>(apPeer); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

// enet's defaults end a peer after 5 to 30 s without an answer; a game on a load screen answers nothing.
ENetPeer* Patient(ENetPeer* apPeer) noexcept
{
    if (apPeer)
        enet_peer_timeout(apPeer, 0, kSilenceMs, kSilenceMs);
    return apPeer;
}

struct EnetLink final : Link
{
    EnetLink() noexcept { ENetInterface::Acquire(); }
    NO_COPY_MOVE(EnetLink);

    ~EnetLink() override
    {
        DropPacket();
        if (m_pHost)
            enet_host_destroy(m_pHost);
        ENetInterface::Release();
    }

    bool Listen(uint16_t aPort, bool aDualStack, size_t aPeers) noexcept override
    {
        ENetAddress address;
        const ENetAddressType cType = aDualStack ? ENET_ADDRESS_TYPE_IPV6 : ENET_ADDRESS_TYPE_IPV4;
        enet_address_build_any(&address, cType);
        address.port = aPort;
        // Socket type ANY with an IPv6 address is how enet6 asks for dual stack: only then does it clear
        // IPV6_V6ONLY. Windows defaults that to 1 (Linux to 0), which silently drops IPv4 / IPv4-mapped clients
        // such as the host's own 127.0.0.1 connection.
        m_pHost = enet_host_create(aDualStack ? ENET_ADDRESS_TYPE_ANY : cType, &address, aPeers, kChannels, 0, 0);
        return m_pHost != nullptr;
    }

    uint16_t ListenLocal(size_t aPeers) noexcept override
    {
        const auto address = LoopbackAddress(0);
        m_pHost = enet_host_create(address.type, &address, aPeers, kChannels, 0, 0);
        if (!m_pHost)
            return 0;
        // A loopback link may pass through Steam's unreliable transport. Leave room for
        // the kind byte and framing so typical 1200-byte paths carry a whole datagram.
        m_pHost->mtu = 1150;
        const auto port = BoundLoopbackPort(m_pHost->socket);
        if (!port)
        {
            enet_host_destroy(m_pHost);
            m_pHost = nullptr;
        }
        return port;
    }

    bool OpenLocal(size_t aPeers) noexcept override
    {
        // ENet uses the same host for either role. ANY would require an IPv6 socket even for 127.0.0.1.
        return ListenLocal(aPeers) != 0;
    }

    bool Open(size_t aPeers) noexcept override
    {
        // No bind address: outgoing only, IPv4 and IPv6.
        m_pHost = enet_host_create(ENET_ADDRESS_TYPE_ANY, nullptr, aPeers, kChannels, 0, 0);
        return m_pHost != nullptr;
    }

    ConnectionId_t Connect(const ENetAddress& acAddress) noexcept override
    {
        return m_pHost ? IdOf(Patient(enet_host_connect(m_pHost, &acAddress, kChannels, 0))) : 0;
    }

    bool Poll(LinkEvent& aEvent) noexcept override
    {
        DropPacket();
        if (!m_pHost)
            return false;
        ENetEvent event;
        while (enet_host_service(m_pHost, &event, 0) > 0)
        {
            aEvent = {};
            aEvent.Connection = IdOf(event.peer);
            aEvent.Code = event.data;
            switch (event.type)
            {
            case ENET_EVENT_TYPE_CONNECT:
                Patient(event.peer); // a listener's peer is made by enet, not by Connect
                // By default enet throws unreliable packets away for a second or more once answers come late, as after
                // one long frame. Both ends compare this value while they connect.
                event.peer->packetThrottleDeceleration = 0;
                aEvent.Type = LinkEvent::Kind::kConnect;
                return true;
            case ENET_EVENT_TYPE_RECEIVE:
                m_pPacket = event.packet;
                aEvent.Type = LinkEvent::Kind::kReceive;
                // enet's C buffer: its length is the packet's own.
#pragma clang unsafe_buffer_usage begin
                aEvent.Data = {m_pPacket->data, m_pPacket->dataLength};
#pragma clang unsafe_buffer_usage end
                return true;
            case ENET_EVENT_TYPE_DISCONNECT: aEvent.Type = LinkEvent::Kind::kDisconnect; return true;
            // enet6 reports a game that stopped answering apart.
            case ENET_EVENT_TYPE_DISCONNECT_TIMEOUT: aEvent.Type = LinkEvent::Kind::kTimeout; return true;
            case ENET_EVENT_TYPE_NONE: break;
            }
        }
        return false;
    }

    bool Send(ConnectionId_t aConnection, const void* apData, uint32_t aSize, bool aReliable) noexcept override
    {
        ENetPacket* pPacket = enet_packet_create(apData, aSize, aReliable ? ENET_PACKET_FLAG_RELIABLE : 0);
        if (!pPacket)
            return false;
        if (enet_peer_send(PeerOf(aConnection), aReliable ? 0 : 1, pPacket) < 0)
        {
            enet_packet_destroy(pPacket);
            return false;
        }
        return true;
    }

    void Flush() noexcept override
    {
        if (m_pHost)
            enet_host_flush(m_pHost);
    }

    void Disconnect(ConnectionId_t aConnection, uint32_t aCode, bool aLater) noexcept override
    {
        aLater ? enet_peer_disconnect_later(PeerOf(aConnection), aCode) : enet_peer_disconnect(PeerOf(aConnection), aCode);
    }

    void Reset(ConnectionId_t aConnection) noexcept override { enet_peer_reset(PeerOf(aConnection)); }

    [[nodiscard]] std::optional<ConnectionQuality> Quality(ConnectionId_t aConnection) const noexcept override
    {
        const ENetPeer* cpPeer = PeerOf(aConnection);
        if (!cpPeer || cpPeer->state != ENET_PEER_STATE_CONNECTED)
            return std::nullopt;
        return ReadQuality(aConnection, *cpPeer);
    }

    [[nodiscard]] bool CanSendBackground(ConnectionId_t aConnection) const noexcept override
    {
        const auto* peer = PeerOf(aConnection);
        // Bytes awaiting acknowledgement can coexist with a new chunk. Unsent reliable data goes first.
        return peer && peer->state == ENET_PEER_STATE_CONNECTED && enet_list_empty(&peer->outgoingSendReliableCommands);
    }

    [[nodiscard]] uint16_t PeerPort(ConnectionId_t aConnection) const noexcept override { return PeerOf(aConnection)->address.port; }

    [[nodiscard]] WireTotals Totals() const noexcept override { return ReadTotals(m_pHost); }

  private:
    void DropPacket() noexcept
    {
        if (m_pPacket)
            enet_packet_destroy(m_pPacket);
        m_pPacket = nullptr;
    }

    ENetHost* m_pHost{};
    ENetPacket* m_pPacket{}; // the last event's, destroyed on the next Poll
};

} // namespace

std::atomic<LinkMaker>& LinkMakerSlot() noexcept
{
    static std::atomic<LinkMaker> s_maker{nullptr};
    return s_maker;
}

std::unique_ptr<Link> MakeLink()
{
    const LinkMaker cMaker = LinkMakerSlot().load(std::memory_order_relaxed);
    return cMaker ? cMaker() : std::make_unique<EnetLink>();
}
} // namespace Net
