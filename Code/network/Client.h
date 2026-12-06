#pragma once

#include <string>
#include <optional>
#include "ConnectionQuality.h"
#include <memory>
#include <vector>
#include "ENetInterface.h"
#include "Link.h"
#include "SynchronizedClock.h"

namespace Net
{
    struct Packet;
    struct Client
    {
        enum EDisconnectReason
        {
            kTimeout,
            kLocalProblem,
            kKicked,
            kCannotResolve,
            kAborted,
            kNormal,
            kHostLeft
        };

        struct Statistics
        {
            uint32_t SentBytes{};
            uint32_t RecvBytes{};
            uint32_t UncompressedSentBytes{};
            uint32_t UncompressedRecvBytes{};
        };

        Client() noexcept;
        virtual ~Client();

        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;

        Client(Client&&) noexcept;
        Client& operator=(Client&&) noexcept;

        bool Connect(const std::string& acEndpoint) noexcept;
        bool ConnectByIp(const std::string& acEndpoint) noexcept;
        // A peer or a resolve under way: a second connect is refused (logged).
        [[nodiscard]] bool IsBusy() const noexcept;
        void Close() noexcept;

        void Update() noexcept;

        virtual void OnConsume(const void* apData, uint32_t aSize) = 0;
        virtual void OnConnected() = 0;
        virtual void OnDisconnected(EDisconnectReason aReason) = 0;
        virtual void OnUpdate() = 0;

        void Send(Packet* apPacket, EPacketFlags acPacketFlags = kReliable) const noexcept;

        [[nodiscard]] bool IsConnected() const noexcept;
        [[nodiscard]] WireTotals GetWireTotals() const noexcept { return m_pLink ? m_pLink->Totals() : WireTotals{}; }
        [[nodiscard]] uint32_t GetRoundTripTime() const noexcept;
        [[nodiscard]] std::optional<ConnectionQuality> GetConnectionQuality() const noexcept;
        [[nodiscard]] Statistics GetStatistics() const noexcept;
        [[nodiscard]] const SynchronizedClock& GetClock() const noexcept;

    private:

        void HandleMessage(const void* apData, uint32_t aSize) noexcept;
        void HandleServerTime(const void* apData, uint32_t aSize) noexcept;
        void HandleCompressedPayload(const void* apData, uint32_t aSize) noexcept;
        // Ends left connections' disconnects at once, the oldest first, until aKeep remain.
        void DropLeaving(size_t aKeep = 0) noexcept;

        // Enet peers: one connection, the rest left ones finishing their disconnect.
        static constexpr size_t kPeers = 4;

        std::unique_ptr<Link> m_pLink;
        ConnectionId_t m_peer{};
        // Left: their queued packets still going, then their disconnect (Close). Each keeps its peer until then: the
        // host's packets for it never reach a new connection still connecting (re/systems/enet-peers.md).
        std::vector<ConnectionId_t> m_leaving;
        bool m_up{}; // m_peer's handshake is done (its connect event)
        SynchronizedClock m_clock;
        uint64_t m_lastStatisticsPoint{};
        mutable Statistics m_currentFrame{};
        Statistics m_previousFrame{};
        void* m_pLoop{};
        void* m_pHandle{};
        bool m_connected{};
    };

    // Stops the network library's worker threads (libuv's thread pool): the plugin is about to be
    // unloaded (hot reload). No network object may be used afterwards.
    void ShutdownNetworkWorkers() noexcept;
}
