#include "LoopbackPort.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <span>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketLength = int;
#else
#include <netinet/in.h>
#include <sys/socket.h>
using SocketLength = socklen_t;
#endif

namespace Net
{
namespace
{
constexpr auto kFamily = ENET_ADDRESS_TYPE_IPV6;
constexpr size_t kMaxDatagram = ENET_PROTOCOL_MAXIMUM_MTU;

ENetAddress Loopback(uint16_t aPort) noexcept
{
    ENetAddress address{};
    enet_address_build_loopback(&address, kFamily);
    address.port = aPort;
    return address;
}
} // namespace

uint16_t BoundPort(ENetSocket aSocket, ENetAddressType aType) noexcept
{
    // enet6's address helper can pass an uninitialized length. Ask the system with the exact size.
    const auto port = [aSocket](auto aAddress) -> uint16_t {
        SocketLength length = sizeof(aAddress);
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the socket API takes sockaddr
        if (getsockname(aSocket, reinterpret_cast<sockaddr*>(&aAddress), &length) != 0 || length != static_cast<SocketLength>(sizeof(aAddress)))
            return 0;
        if constexpr (requires { aAddress.sin_port; })
            return ntohs(aAddress.sin_port);
        else
            return ntohs(aAddress.sin6_port);
    };
    return aType == ENET_ADDRESS_TYPE_IPV4 ? port(sockaddr_in{}) : port(sockaddr_in6{});
}

LoopbackPort::LoopbackPort() noexcept
{
    ENetInterface::Acquire();
}

LoopbackPort::~LoopbackPort()
{
    Close();
    ENetInterface::Release();
}

bool LoopbackPort::Open() noexcept
{
    Close();
    m_socket = enet_socket_create(kFamily, ENET_SOCKET_TYPE_DATAGRAM);
    if (m_socket == ENET_SOCKET_NULL)
    {
        spdlog::error("LoopbackPort: no socket");
        return false;
    }
    const auto address = Loopback(0);
    const char* pFailed = nullptr;
    if (enet_socket_bind(m_socket, &address) < 0)
        pFailed = "bind";
    else
    {
        m_port = BoundPort(m_socket, kFamily);
        if (!m_port)
            pFailed = "getsockname";
        else if (enet_socket_set_option(m_socket, ENET_SOCKOPT_NONBLOCK, 1) < 0)
            pFailed = "nonblock";
    }
    if (pFailed)
    {
        spdlog::error("LoopbackPort: {} failed", pFailed);
        Close();
        return false;
    }
    return true;
}

void LoopbackPort::Close() noexcept
{
    if (m_socket != ENET_SOCKET_NULL)
        enet_socket_destroy(m_socket);
    m_socket = ENET_SOCKET_NULL;
    m_port = 0;
}

std::vector<LoopbackPort::Datagram> LoopbackPort::Receive() noexcept
{
    std::vector<Datagram> datagrams;
    if (m_socket == ENET_SOCKET_NULL)
        return datagrams;
    // Leave one extra byte so a truncated datagram cannot look like a full MTU.
    std::array<uint8_t, kMaxDatagram + 1> data{};
    const auto local = Loopback(0);
    while (true)
    {
        ENetAddress from{};
        ENetBuffer buffer{};
        buffer.data = data.data();
        buffer.dataLength = data.size();
        const int cReceived = enet_socket_receive(m_socket, &from, &buffer, 1);
        if (cReceived <= 0)
            break;
        if (static_cast<size_t>(cReceived) > kMaxDatagram || !from.port || from.type != kFamily ||
            !std::ranges::equal(from.host.v6, local.host.v6))
            continue;
        const auto cBytes = std::span(data).first(static_cast<size_t>(cReceived));
        datagrams.push_back({from.port, std::vector<uint8_t>(cBytes.begin(), cBytes.end())});
    }
    return datagrams;
}

bool LoopbackPort::SendTo(uint16_t aPort, const void* apData, size_t aSize) noexcept
{
    if (m_socket == ENET_SOCKET_NULL || !aPort || !apData || !aSize || aSize > kMaxDatagram)
        return false;
    const auto to = Loopback(aPort);
    ENetBuffer buffer{};
    buffer.data = const_cast<void*>(apData); // NOLINT(cppcoreguidelines-pro-type-const-cast): enet only reads it
    buffer.dataLength = aSize;
    return enet_socket_send(m_socket, &to, &buffer, 1) == static_cast<int>(aSize);
}
} // namespace Net
