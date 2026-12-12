#pragma once

#include "ENetInterface.h"

#include <NoCopyMove.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Net
{
// Zero when the system cannot read the bound address.
[[nodiscard]] uint16_t BoundPort(ENetSocket aSocket, ENetAddressType aType) noexcept;

// One end of a Steam tunnel. Bind only to ::1, like Link::ListenLocal.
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
    std::vector<Datagram> Receive() noexcept;
    bool SendTo(uint16_t aPort, const void* apData, size_t aSize) noexcept;

private:
    ENetSocket m_socket{ENET_SOCKET_NULL};
    uint16_t m_port{};
};
} // namespace Net
