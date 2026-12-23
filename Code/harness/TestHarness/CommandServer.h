#pragma once

#include <NoCopyMove.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace TestHarness
{
// Test-harness command socket (scripts/coop_test.py): line-delimited JSON on 127.0.0.1, served on the game thread
// every frame. The port is in <control dir>/rpc.json.
class CommandServer
{
public:
    // One request line in, its reply out, no newlines.
    using THandler = std::function<std::string(const std::string&)>;

    CommandServer() = default;
    ~CommandServer();
    NO_COPY_MOVE(CommandServer);

    // Opens the socket and writes rpc.json into aDirectory; false if it could not.
    bool Start(const std::string& aDirectory, THandler aHandler);
    // Game thread, every frame: accepts, reads, answers and sends without blocking.
    void Poll();
    // Closes the socket and every connection (the plugin unloads).
    void Stop();

private:
    struct Client
    {
        uintptr_t Socket;
        std::string Inbound;
        std::string Outbound;
    };

    uintptr_t m_listener = ~uintptr_t(0);
    std::vector<Client> m_clients;
    THandler m_handler;
};
} // namespace TestHarness
