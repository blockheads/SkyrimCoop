#include "TestHarness/CommandServer.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdlib>
#include <string>
#include <fstream>

namespace TestHarness
{
namespace
{
void CloseSocket(uintptr_t aSocket)
{
    closesocket(static_cast<SOCKET>(aSocket));
}

void SetNonBlocking(SOCKET aSocket)
{
    u_long nonBlocking = 1;
    ioctlsocket(aSocket, static_cast<long>(FIONBIO), &nonBlocking);
}
} // namespace

CommandServer::~CommandServer()
{
    Stop();
}

void CommandServer::Stop()
{
    for (Client& client : m_clients)
    {
        client.Replies.Wait();
        CloseSocket(client.Socket);
    }
    m_clients.clear();
    m_closed.clear(); // waits: the workers run this DLL's code
    if (m_listener != ~uintptr_t(0))
        CloseSocket(m_listener);
    m_listener = ~uintptr_t(0);
}

bool CommandServer::Start(const std::string& aDirectory, THandler aHandler)
{
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
        return false;

    const SOCKET cListener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (cListener == INVALID_SOCKET)
        return false;

    // Loopback, or the game's own network namespace link (SKYRIMCOOP_COMMAND_ADDRESS, coop_test.py's client user).
    const char* pBind = std::getenv("SKYRIMCOOP_COMMAND_ADDRESS");
    const std::string cBind = pBind && *pBind ? pBind : "127.0.0.1";
    sockaddr_in address{};
    address.sin_family = AF_INET;
    if (inet_pton(AF_INET, cBind.c_str(), &address.sin_addr) != 1)
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0; // Any free port: two games run side by side.
    int length = sizeof(address);
    if (bind(cListener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || listen(cListener, 4) != 0 ||
        getsockname(cListener, reinterpret_cast<sockaddr*>(&address), &length) != 0)
    {
        closesocket(cListener);
        return false;
    }
    SetNonBlocking(cListener);

    m_listener = cListener;
    m_handler = std::move(aHandler);

    const int cPort = ntohs(address.sin_port);
    std::ofstream(aDirectory + "/rpc.json", std::ios::trunc)
        << "{\"address\": \"" << cBind << "\", \"port\": " << cPort << ", \"pid\": " << GetCurrentProcessId() << "}\n";
    spdlog::info("Command server listening on {}:{}", cBind, cPort);
    return true;
}

void CommandServer::Poll()
{
    if (m_listener == ~uintptr_t(0))
        return;

    for (SOCKET accepted = 0; (accepted = accept(static_cast<SOCKET>(m_listener), nullptr, nullptr)) != INVALID_SOCKET;)
    {
        SetNonBlocking(accepted);
        m_clients.push_back({static_cast<uintptr_t>(accepted), {}, {}, {}});
    }

    for (Client& client : m_clients)
    {
        const auto cSocket = static_cast<SOCKET>(client.Socket);
        char buffer[4096];
        int received = 0;
        while ((received = recv(cSocket, buffer, sizeof(buffer), 0)) > 0)
            client.Inbound.append(buffer, static_cast<size_t>(received));
        if (received == 0 || (received < 0 && WSAGetLastError() != WSAEWOULDBLOCK))
        {
            // A caller that timed out: what it asked and what it never got.
            if (!client.Inbound.empty() || !client.Outbound.empty() || !client.Replies.Empty())
                spdlog::debug("Harness client closed: request unhandled '{}', {} reply bytes unsent{}",
                              client.Inbound.substr(0, client.Inbound.find('\n')).substr(0, 120), client.Outbound.size(),
                              client.Replies.Empty() ? "" : ", replies still being built");
            CloseSocket(client.Socket);
            client.Socket = ~uintptr_t(0);
            continue;
        }

        for (size_t end = 0; (end = client.Inbound.find('\n')) != std::string::npos;)
        {
            const std::string cRequest = client.Inbound.substr(0, end);
            client.Inbound.erase(0, end + 1);
            // A command that ran is answered this frame: a long frame next (a load) must not hold its reply back.
            if (Reply reply = m_handler(cRequest); reply.Later)
                client.Replies.Push(std::move(reply.Later));
            else
                client.Replies.Push(std::move(reply.Ready));
        }
        client.Replies.Drain(client.Outbound);

        while (!client.Outbound.empty())
        {
            const int cSent = send(cSocket, client.Outbound.data(), static_cast<int>(client.Outbound.size()), 0);
            if (cSent <= 0)
                break; // Full send buffer: the rest goes next frame.
            client.Outbound.erase(0, static_cast<size_t>(cSent));
        }
    }

    for (Client& client : m_clients)
        if (client.Socket == ~uintptr_t(0) && !client.Replies.Finished())
            m_closed.push_back(std::move(client.Replies));
    std::erase_if(m_clients, [](const Client& acClient) { return acClient.Socket == ~uintptr_t(0); });
    std::erase_if(m_closed, [](const ReplyQueue& acReplies) { return acReplies.Finished(); });
}
} // namespace TestHarness
