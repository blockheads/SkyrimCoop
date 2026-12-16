#pragma once

#include "ENetInterface.h"

#include <NoCopyMove.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Net
{
// The local listener, dialer and Steam tunnel all use the same IPv4 endpoint.
[[nodiscard]] ENetAddress LoopbackAddress(uint16_t aPort) noexcept;
// Zero unless the socket is bound to 127.0.0.1.
[[nodiscard]] uint16_t BoundLoopbackPort(ENetSocket aSocket) noexcept;

// One end of a Steam tunnel.
struct LoopbackPort
{
    struct Datagram
    {
        uint16_t From{}; // the sender's port
        std::vector<uint8_t> Data;
    };

    LoopbackPort() noexcept;
    ~LoopbackPort();
    NO_COPY_MOVE(LoopbackPort);

    // Binds a free port.
    bool Open() noexcept;
    void Close() noexcept;
    [[nodiscard]] uint16_t Port() const noexcept { return m_port; }
    [[nodiscard]] bool IsOpen() const noexcept { return m_port != 0; }

    // Poll for complete, nonempty ENet datagrams up to ENET_PROTOCOL_MAXIMUM_MTU bytes.
    // Bound socket reads, including rejected datagrams. Leave the rest queued for the next frame.
    std::vector<Datagram> Receive(size_t aBudget = 256) noexcept;
    bool SendTo(uint16_t aPort, const void* apData, size_t aSize) noexcept;

private:
    ENetSocket m_socket{ENET_SOCKET_NULL};
    uint16_t m_port{};
};
} // namespace Net
