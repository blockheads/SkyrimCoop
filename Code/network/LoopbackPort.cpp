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
constexpr size_t kMaxDatagram = ENET_PROTOCOL_MAXIMUM_MTU;
} // namespace

ENetAddress LoopbackAddress(uint16_t aPort) noexcept
{
    ENetAddress address{};
    enet_address_build_loopback(&address, ENET_ADDRESS_TYPE_IPV4);
    address.port = aPort;
    return address;
}

uint16_t BoundLoopbackPort(ENetSocket aSocket) noexcept
{
    // enet6's address helper can pass an uninitialized length. Ask the system with the exact size.
    sockaddr_in address{};
    SocketLength length = sizeof(address);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the socket API takes sockaddr
    if (getsockname(aSocket, reinterpret_cast<sockaddr*>(&address), &length) != 0 ||
        length != static_cast<SocketLength>(sizeof(address)) || address.sin_family != AF_INET ||
        ntohl(address.sin_addr.s_addr) != INADDR_LOOPBACK)
        return 0;
    return ntohs(address.sin_port);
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
    const auto address = LoopbackAddress(0);
    m_socket = enet_socket_create(address.type, ENET_SOCKET_TYPE_DATAGRAM);
    if (m_socket == ENET_SOCKET_NULL)
    {
        spdlog::error("LoopbackPort: no socket");
        return false;
    }
    const char* pFailed = nullptr;
    if (enet_socket_bind(m_socket, &address) < 0)
        pFailed = "bind";
    else
    {
        m_port = BoundLoopbackPort(m_socket);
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

std::vector<LoopbackPort::Datagram> LoopbackPort::Receive(size_t aBudget) noexcept
{
    std::vector<Datagram> datagrams;
    if (m_socket == ENET_SOCKET_NULL)
        return datagrams;
    // Leave one extra byte so a truncated datagram cannot look like a full MTU.
    std::array<uint8_t, kMaxDatagram + 1> data{};
    const auto local = LoopbackAddress(0);
    for (size_t i = 0; i < aBudget; ++i)
    {
        ENetAddress from{};
        ENetBuffer buffer{};
        buffer.data = data.data();
        buffer.dataLength = data.size();
        const int cReceived = enet_socket_receive(m_socket, &from, &buffer, 1);
        // enet6 returns -2 for a truncated packet (WSAEMSGSIZE) or an interrupted receive.
        if (cReceived == -2)
            continue;
        if (cReceived <= 0)
            break;
        if (static_cast<size_t>(cReceived) > kMaxDatagram || !from.port || from.type != local.type ||
            !std::ranges::equal(from.host.v4, local.host.v4))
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
    const auto to = LoopbackAddress(aPort);
    ENetBuffer buffer{};
    buffer.data = const_cast<void*>(apData); // NOLINT(cppcoreguidelines-pro-type-const-cast): enet only reads it
    buffer.dataLength = aSize;
    return enet_socket_send(m_socket, &to, &buffer, 1) == static_cast<int>(aSize);
}
} // namespace Net
