#include "UdpRelay.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstdlib>
#include <format>
#include <sstream>

namespace GameTest
{
namespace
{
sockaddr_in Loopback(uint16_t aPort)
{
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(aPort);
    return address;
}

// A non-blocking UDP socket on 127.0.0.1, on a port the system picks.
intptr_t BindLoopback(uint16_t& aPort)
{
    const auto cSocket = ::socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in address = Loopback(0);
#ifdef _WIN32
    const bool cOpened = cSocket != INVALID_SOCKET;
#else
    const bool cOpened = cSocket >= 0;
#endif
    // No socket or no port: port 0, which nothing reaches.
    if (!cOpened || ::bind(cSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
    {
        aPort = 0;
        return static_cast<intptr_t>(cSocket);
    }
#ifdef _WIN32
    u_long nonBlocking = 1;
    ::ioctlsocket(cSocket, FIONBIO, &nonBlocking);
    // A datagram to a closed port would fail the next recvfrom (WSAECONNRESET) and end that pump early.
    BOOL reportReset = FALSE;
    DWORD bytes = 0;
    ::WSAIoctl(cSocket, SIO_UDP_CONNRESET, &reportReset, sizeof(reportReset), nullptr, 0, &bytes, nullptr, nullptr);
#else
    ::fcntl(cSocket, F_SETFL, ::fcntl(cSocket, F_GETFL) | O_NONBLOCK);
#endif
    socklen_t length = sizeof(address);
    ::getsockname(cSocket, reinterpret_cast<sockaddr*>(&address), &length);
    aPort = ntohs(address.sin_port);
    return static_cast<intptr_t>(cSocket);
}
} // namespace

std::string NetConditions::Describe() const
{
    return std::format("delay {} ms, jitter {} ms, loss {}%, seed {}", DelayMs, JitterMs, LossPercent, Seed);
}

NetConditions NetConditions::FromEnvironment()
{
    NetConditions conditions;
    const char* cpValue = std::getenv("COOP_NET");
    if (!cpValue)
        return conditions;
    std::stringstream stream(cpValue);
    std::string item;
    while (std::getline(stream, item, ','))
    {
        const auto cEquals = item.find('=');
        if (cEquals == std::string::npos)
            continue;
        const std::string cKey = item.substr(0, cEquals);
        const int cValue = static_cast<int>(std::strtol(item.c_str() + cEquals + 1, nullptr, 10));
        if (cKey == "delay")
            conditions.DelayMs = cValue;
        else if (cKey == "jitter")
            conditions.JitterMs = cValue;
        else if (cKey == "loss")
            conditions.LossPercent = cValue;
        else if (cKey == "seed")
            conditions.Seed = static_cast<uint32_t>(cValue);
    }
    return conditions;
}

UdpRelay::UdpRelay(uint16_t aHostPort, const NetConditions& acConditions, uint32_t aSeed)
    : m_hostPort(aHostPort), m_conditions(acConditions), m_random(aSeed)
{
#ifdef _WIN32
    WSADATA data;
    ::WSAStartup(MAKEWORD(2, 2), &data); // counted: enet's own start and cleanup are unaffected
#endif
    m_guestSide = BindLoopback(m_port);
    uint16_t hostSidePort = 0;
    m_hostSide = BindLoopback(hostSidePort);
}

UdpRelay::~UdpRelay()
{
#ifdef _WIN32
    ::closesocket(static_cast<SOCKET>(m_guestSide));
    ::closesocket(static_cast<SOCKET>(m_hostSide));
    ::WSACleanup();
#else
    ::close(static_cast<int>(m_guestSide));
    ::close(static_cast<int>(m_hostSide));
#endif
}

void UdpRelay::SendTo(Socket aSocket, const std::vector<char>& acData, uint16_t aPort)
{
    const sockaddr_in cTo = Loopback(aPort);
#ifdef _WIN32
    ::sendto(static_cast<SOCKET>(aSocket), acData.data(), static_cast<int>(acData.size()), 0,
             reinterpret_cast<const sockaddr*>(&cTo), sizeof(cTo));
#else
    ::sendto(static_cast<int>(aSocket), acData.data(), acData.size(), 0, reinterpret_cast<const sockaddr*>(&cTo),
             sizeof(cTo));
#endif
}

void UdpRelay::Receive(Socket aSocket, bool aToHost)
{
    char buffer[65536];
    while (true)
    {
        sockaddr_in from{};
        socklen_t length = sizeof(from);
#ifdef _WIN32
        const auto cSize = ::recvfrom(static_cast<SOCKET>(aSocket), buffer, sizeof(buffer), 0,
                                      reinterpret_cast<sockaddr*>(&from), &length);
#else
        const auto cSize = ::recvfrom(static_cast<int>(aSocket), buffer, sizeof(buffer), 0,
                                      reinterpret_cast<sockaddr*>(&from), &length);
#endif
        if (cSize < 0)
            return;
        // The guest's client may come back on another port (a new connection): its answers go there.
        if (aToHost)
            m_guestPort = ntohs(from.sin_port);
        if (std::uniform_int_distribution<int>(0, 99)(m_random) < m_conditions.LossPercent)
        {
            ++Dropped;
            continue;
        }
        const int cJitter =
            m_conditions.JitterMs ? std::uniform_int_distribution<int>(0, m_conditions.JitterMs)(m_random) : 0;
        const auto cDue = Clock::now() + std::chrono::milliseconds(m_conditions.DelayMs + cJitter);
        m_held.emplace(cDue, Datagram{aToHost, std::vector<char>(buffer, buffer + cSize)});
    }
}

void UdpRelay::Pump()
{
    Receive(m_guestSide, true);
    Receive(m_hostSide, false);
    const auto cNow = Clock::now();
    while (!m_held.empty() && m_held.begin()->first <= cNow)
    {
        const auto& cDatagram = m_held.begin()->second;
        if (cDatagram.ToHost)
            SendTo(m_hostSide, cDatagram.Data, m_hostPort);
        else if (m_guestPort)
            SendTo(m_guestSide, cDatagram.Data, *m_guestPort);
        ++Relayed;
        m_held.erase(m_held.begin());
    }
}
} // namespace GameTest
