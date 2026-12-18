#include <Link.h>
#include <LoopbackPort.h>
#include <Silence.h>
#include <catch2/catch.hpp>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>

namespace
{
struct LoopbackPair
{
    std::unique_ptr<Net::Link> host = Net::MakeLink();
    std::unique_ptr<Net::Link> guest = Net::MakeLink();
    Net::ConnectionId_t connection{};

    LoopbackPair()
    {
        const auto port = host->ListenLocal(4);
        REQUIRE(port);
        REQUIRE(guest->OpenLocal(1));
        connection = guest->Connect(Net::LoopbackAddress(port));
        REQUIRE(connection);
        bool hostSaw = false, guestSaw = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        Net::LinkEvent event;
        while (!(hostSaw && guestSaw))
        {
            if (std::chrono::steady_clock::now() >= deadline)
                FAIL("Timed out connecting over loopback");
            while (host->Poll(event))
                hostSaw = hostSaw || event.Type == Net::LinkEvent::Kind::kConnect;
            while (guest->Poll(event))
                guestSaw = guestSaw || event.Type == Net::LinkEvent::Kind::kConnect;
            std::this_thread::yield();
        }
    }

    // The host's game services nothing (a load screen) while enet's clock moves aMs on; the guest keeps playing and
    // sending. Returns the milliseconds into the silence at which the guest lost the host, or 0.
    uint32_t HostSilentFor(uint32_t aMs)
    {
        constexpr uint32_t cStep = 250;
        const uint8_t byte = 1;
        auto clock = enet_time_get();
        Net::LinkEvent event;
        for (uint32_t elapsed = cStep; elapsed <= aMs; elapsed += cStep)
        {
            clock += cStep;
            enet_time_set(clock);
            if (elapsed % 1000 == 0)
                guest->Send(connection, &byte, 1, true);
            guest->Flush();
            while (guest->Poll(event))
                if (event.Type == Net::LinkEvent::Kind::kTimeout || event.Type == Net::LinkEvent::Kind::kDisconnect)
                    return elapsed;
        }
        return 0;
    }
};
} // namespace

TEST_CASE("A guest keeps a host that answers nothing through a long load screen", "[join][loopback][silence]")
{
    LoopbackPair games;
    // guest-guard-arrest-fine, 12-18 09:56: the host's 15.6 s load after the fine dropped the guest.
    CHECK(games.HostSilentFor(20'000) == 0);
}

TEST_CASE("A guest still learns that a host is gone, once the silence limit has passed", "[join][loopback][silence]")
{
    LoopbackPair games;
    // enet looks at a peer's silence only when a resend falls due, and each resend waits twice as long as the last:
    // the loss comes at the first resend past the limit, before twice the limit (166.5 s measured with 90 s).
    const auto lost = games.HostSilentFor(Net::kSilenceMs * 3);
    CHECK(lost >= Net::kSilenceMs);
    CHECK(lost <= 60'000);
}
