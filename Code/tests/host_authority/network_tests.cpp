// HostNetwork runs on the host's game frame (HostService::OnUpdate): it must never block it.
#include <core/HostNetwork.h>

#include <network/Client.h>
#include <NoCopyMove.h>

#include <catch2/catch.hpp>

#include <chrono>
#include <format>
#include <functional>

namespace
{
// A guest's end of the connection, nothing more.
struct Guest final : Net::Client
{
    Guest() = default;
    NO_COPY_MOVE(Guest);
    // Closes while OnDisconnected is still ours (~Client's Close would call it pure).
    ~Guest() override
    {
        Close();
    }

    void OnConsume(std::span<const uint8_t>) override
    {
    }
    void OnConnected() override
    {
    }
    void OnDisconnected(EDisconnectReason) override
    {
    }
    void OnUpdate() override
    {
    }
};

std::chrono::milliseconds Timed(const std::function<void()>& acAction)
{
    const auto cStart = std::chrono::steady_clock::now();
    acAction();
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - cStart);
}
} // namespace

TEST_CASE("Network: the host's listener and a guest's connection never block the frame", "[HostAuthority][Network]")
{
    HostNetwork network;
    REQUIRE(network.Listen(21640));
    Guest guest;
    REQUIRE(guest.Connect(std::format("127.0.0.1:{}", network.GetPort())));
    const auto cDeadline = std::chrono::steady_clock::now() + 2s;
    while (!guest.IsConnected() && std::chrono::steady_clock::now() < cDeadline)
    {
        network.Update();
        guest.Update();
    }
    REQUIRE(guest.IsConnected());

    // 100 frames of the listener: a sleep in each would take 200 ms.
    CHECK(Timed([&] {
              for (int i = 0; i < 100; ++i)
                  network.Update();
          }) < 50ms);
    // Leaving, with no answer to wake either side: each waited 100 ms for one.
    const uint16_t cPort = network.GetPort();
    CHECK(Timed([&] { network.Close(); }) < 50ms);
    Guest unanswered;
    REQUIRE(unanswered.Connect(std::format("127.0.0.1:{}", cPort)));
    CHECK(Timed([&] { unanswered.Close(); }) < 50ms);
}

// A join while joined (2026-11-18): the guest's one-peer ENet host had no free peer, the second connect lost the live
// one, the host kept it and every later join was unreachable. The second connect is refused; the first stays.
TEST_CASE("Network: a guest's second connect keeps its first connection", "[HostAuthority][Network]")
{
    HostNetwork network;
    REQUIRE(network.Listen(21650));
    const std::string cEndpoint = std::format("127.0.0.1:{}", network.GetPort());
    const auto cPump = [&](Guest& aGuest, const std::function<bool()>& acDone) {
        const auto cDeadline = std::chrono::steady_clock::now() + 2s;
        while (!acDone() && std::chrono::steady_clock::now() < cDeadline)
        {
            network.Update();
            aGuest.Update();
        }
        return acDone();
    };
    Guest guest;
    REQUIRE(guest.Connect(cEndpoint));
    REQUIRE(cPump(guest, [&] { return guest.IsConnected() && network.GetClientCount() == 1; }));

    CHECK_FALSE(guest.Connect(cEndpoint));
    CHECK_FALSE(guest.Connect(cEndpoint));
    cPump(guest, [] { return false; }); // the resolve a refused connect would have started
    CHECK(guest.IsConnected());

    // Its leave still reaches the host, and it can join again.
    guest.Close();
    CHECK(cPump(guest, [&] { return network.GetClientCount() == 0; }));
    REQUIRE(guest.Connect(cEndpoint));
    CHECK(cPump(guest, [&] { return guest.IsConnected() && network.GetClientCount() == 1; }));
}

TEST_CASE("Network: a literal address with a bad port is refused, never thrown", "[HostAuthority][Network]")
{
    // Review of PR #210: the debug Connect field's "127.0.0.1:" reached std::stoi under noexcept.
    Guest guest;
    for (const char* cEndpoint : {"127.0.0.1:", "127.0.0.1:abc", "127.0.0.1:70000", "127.0.0.1:12x"})
    {
        CHECK_FALSE(guest.Connect(cEndpoint));
        CHECK_FALSE(guest.IsConnected());
    }
}
