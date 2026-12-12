#pragma once

// What Client and Server send and receive through: enet (EnetLink), or GameTests' in-memory line
// (docs/design/testing.md, Test time). A connection is a ConnectionId_t; 0 is none.
#include "ConnectionQuality.h"
#include "ENetInterface.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace Net
{
struct LinkEvent
{
    enum class Kind : uint8_t
    {
        kConnect,
        kReceive,
        kDisconnect, // Code: the far side's reason
        kTimeout,
    };
    Kind Type{};
    ConnectionId_t Connection{};
    std::span<const uint8_t> Data; // kReceive: valid until the next Poll
    uint32_t Code{};
};

struct Link
{
    virtual ~Link() = default;

    // The host's listener: up to aPeers connections on aPort (dual stack: IPv4 clients too).
    virtual bool Listen(uint16_t aPort, bool aDualStack, size_t aPeers) noexcept = 0;
    // A listener for games on this machine only. Returns its ephemeral loopback port or zero.
    [[nodiscard]] virtual uint16_t ListenLocal(size_t aPeers) noexcept = 0;
    // A game's outgoing side: aPeers enet peers, one per connection it holds at a time.
    virtual bool Open(size_t aPeers) noexcept = 0;
    // Dial only on loopback. In-memory links have no socket family to select.
    [[nodiscard]] virtual bool OpenLocal(size_t aPeers) noexcept { return Open(aPeers); }
    virtual ConnectionId_t Connect(const ENetAddress& acAddress) noexcept = 0;

    // The next event; false when there is none.
    virtual bool Poll(LinkEvent& aEvent) noexcept = 0;
    virtual bool Send(ConnectionId_t aConnection, const void* apData, uint32_t aSize, bool aReliable) noexcept = 0;
    // Loopback fakes drain immediately. A real transport can reserve its queue for live traffic.
    [[nodiscard]] virtual bool CanSendBackground(ConnectionId_t) const noexcept { return true; }
    virtual void Flush() noexcept = 0;
    // Ends it with aCode; Later: once what is queued for it is delivered.
    virtual void Disconnect(ConnectionId_t aConnection, uint32_t aCode, bool aLater = false) noexcept = 0;
    // Forgets it at once, telling no one.
    virtual void Reset(ConnectionId_t aConnection) noexcept = 0;

    [[nodiscard]] virtual std::optional<ConnectionQuality> Quality(ConnectionId_t aConnection) const noexcept = 0;
    // The far side's port (a tunnel's end on this machine, Server::FindLocalConnection).
    [[nodiscard]] virtual uint16_t PeerPort(ConnectionId_t aConnection) const noexcept = 0;
    [[nodiscard]] virtual WireTotals Totals() const noexcept = 0;
};

using LinkMaker = std::unique_ptr<Link> (*)();
// What makes the links in place of enet's, when set: GameTests' in-memory network. None in a game.
[[nodiscard]] std::atomic<LinkMaker>& LinkMakerSlot() noexcept;
// An enet link, or the slot's.
[[nodiscard]] std::unique_ptr<Link> MakeLink();
} // namespace Net
