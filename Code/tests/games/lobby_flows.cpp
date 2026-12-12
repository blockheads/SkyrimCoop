#include <catch2/catch.hpp>
#include <fake/FakeSteam.h>
#include <join/rules/Lobby.h>
#include <network/Link.h>
#include <network/LoopbackPort.h>
#include <plugin/Play/SteamRoom.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <thread>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint64_t hostId = 76561198000000011ULL;
constexpr uint64_t guestId = 76561198000000012ULL;
constexpr uint64_t otherId = 76561198000000013ULL;
using State = SteamRoom::State;
using Kind = Net::LinkEvent::Kind;

void Until(auto aDone)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!aDone())
    {
        if (std::chrono::steady_clock::now() >= deadline)
            FAIL("Timed out servicing the local ENet links through SteamRoom");
        std::this_thread::yield();
    }
}

struct Rooms
{
    SteamHub hub;
    FakeSteam ana{hub, hostId}, ben{hub, guestId};
    const std::unique_ptr<Net::Link> server = Net::MakeLink(), dialer = Net::MakeLink();
    const uint16_t listener = server->ListenLocal(3);
    const uint16_t source = dialer->ListenLocal(1);
    SteamRoom host{ana}, guest{ben};
    uint64_t now{100}, lobby{};
    uint16_t guestEnd{}, hostEnd{};
    Net::ConnectionId_t toHost{}, toGuest{};

    void Host()
    {
        REQUIRE(listener != 0);
        REQUIRE(source != 0);
        REQUIRE(host.Host(listener));
        CHECK_FALSE(host.Invite(guestId));
        (void)host.Update(now++);
        CHECK_FALSE(host.Ready());
        (void)host.Update(now++);
        REQUIRE(host.Ready());
        REQUIRE(host.GetStatus().owner == hostId);
        lobby = host.GetStatus().lobby;
        REQUIRE(lobby != 0);
    }

    void Dial()
    {
        REQUIRE(guest.Join(lobby, source));
        CHECK_FALSE(guest.Update(now++).opened);
        CHECK_FALSE(guest.Update(now++).opened);
        REQUIRE(guest.GetStatus().state == State::Connecting);
    }

    void Open()
    {
        Dial();
        CHECK_FALSE(host.Update(now++).opened);
        const auto events = guest.Update(now++);
        REQUIRE(events.opened);
        REQUIRE(events.opened->account == hostId);
        guestEnd = events.opened->port;
        REQUIRE(guestEnd != 0);
        CHECK(guest.Account(guestEnd) == hostId);
        REQUIRE(guest.Ready());
        CHECK_FALSE(host.Update(now++).opened);
        CHECK_FALSE(guest.Update(now++).opened);
    }

    void Connect()
    {
        Open();
        toHost = dialer->Connect(Net::LoopbackAddress(guestEnd));
        REQUIRE(toHost != 0);
        bool connected = false;
        Until([&] {
            REQUIRE(host.Update(now).closed.empty());
            REQUIRE(guest.Update(now++).closed.empty());
            Net::LinkEvent event;
            while (dialer->Poll(event))
            {
                REQUIRE(event.Type == Kind::kConnect);
                CHECK(event.Connection == toHost);
                CHECK(dialer->PeerPort(toHost) == guestEnd);
                connected = true;
            }
            while (server->Poll(event))
            {
                REQUIRE(event.Type == Kind::kConnect);
                toGuest = event.Connection;
                hostEnd = server->PeerPort(toGuest);
                REQUIRE(host.Account(hostEnd) == guestId);
            }
            server->Flush();
            dialer->Flush();
            host.Flush();
            guest.Flush();
            return connected && toGuest != 0;
        });
    }
};
} // namespace

TEST_CASE_METHOD(Rooms, "Steam requests are delivered while idle, active and failed without switching lobbies",
                 "[steam][lobby][infrastructure]")
{
    ben.launch.Apps = "+connect_lobby 123456789012345678";
    if (GENERATE(false, true))
        ben.ChooseJoin(123456789012345678ULL);
    const auto start = guest.Update(now++);
    REQUIRE(start.joinRequests == std::vector<uint64_t>{123456789012345678ULL});
    CHECK(guest.GetStatus().state == State::Idle);
    CHECK(guest.Update(now++).joinRequests.empty());

    Host();
    ana.ChooseJoin(55);
    CHECK(host.Update(now++).joinRequests == std::vector<uint64_t>{55});
    CHECK_FALSE(host.Join(55, listener));
    CHECK(host.GetStatus().lobby == lobby);
    CHECK(host.Ready());

    REQUIRE(guest.Join(55, source));
    (void)guest.Update(now++);
    (void)guest.Update(now++);
    CHECK(guest.Failed());
    CHECK_FALSE(guest.GetStatus().reason.empty());
    ben.ChooseJoin(lobby);
    CHECK(guest.Update(now++).joinRequests == std::vector<uint64_t>{lobby});
    guest.Stop();
    CHECK(guest.Update(now++).joinRequests.empty());
}

TEST_CASE_METHOD(
    Rooms, "An invited friend dials the authenticated Steam endpoint and ENet receives the last message before close",
    "[steam][lobby][req:features/session:R1]")
{
    const bool hostLeaves = GENERATE(false, true);
    Host();
    REQUIRE(host.Invite(guestId));
    REQUIRE(ben.invites.size() == 1);
    ben.ChooseJoin(ben.invites.front().first);
    REQUIRE(guest.Update(now++).joinRequests == std::vector<uint64_t>{lobby});
    Connect();

    const auto& sender = hostLeaves ? server : dialer;
    const auto& receiver = hostLeaves ? dialer : server;
    auto& leaving = hostLeaves ? host : guest;
    auto& remaining = hostLeaves ? guest : host;
    const auto port = hostLeaves ? guestEnd : hostEnd;
    const auto account = hostLeaves ? hostId : guestId;
    const std::array<uint8_t, 4> last{1, 0, 2, 255};
    REQUIRE(sender->Send(hostLeaves ? toGuest : toHost, last.data(), last.size(), true));
    sender->Flush();
    leaving.Flush();
    leaving.Stop();
    REQUIRE(remaining.Update(now++).closed.empty());
    REQUIRE(remaining.Account(port) == account);
    Until([&] {
        Net::LinkEvent event;
        if (!receiver->Poll(event))
            return false;
        REQUIRE(event.Type == Kind::kReceive);
        CHECK(std::ranges::equal(event.Data, last));
        return true;
    });
    remaining.Flush();
    const auto events = remaining.Update(now++);
    REQUIRE(events.closed.size() == 1);
    CHECK(events.closed.front().port == port);
    CHECK(events.closed.front().account == account);
    CHECK_FALSE(events.closed.front().reason.empty());
    CHECK(remaining.Account(port) == 0);
    CHECK(remaining.Failed() == hostLeaves);
    CHECK(remaining.Ready() != hostLeaves);
    CHECK(remaining.Update(now++).closed.empty());
}

TEST_CASE_METHOD(Rooms, "A different lobby protocol fails before dialing and frees the lobby for another join",
                 "[steam][lobby][req:features/session:R6]")
{
    Host();
    REQUIRE(ana.SetLobbyData(lobby, "skyrimcoop_protocol", "1"));
    REQUIRE(guest.Join(lobby, source));
    (void)guest.Update(now++);
    CHECK_FALSE(guest.Update(now++).opened);
    REQUIRE(guest.Failed());
    CHECK(guest.GetStatus().reason.find("protocol") != std::string::npos);
    CHECK_FALSE(ana.IsLobbyMember(lobby, guestId));
    CHECK(ana.Poll().Incoming.empty());
    REQUIRE(ana.SetLobbyData(lobby, "skyrimcoop_protocol", std::string(kLobbyProtocol)));
    Open();
}

TEST_CASE_METHOD(Rooms, "Unknown UDP ports, nonmembers and duplicate Steam connections cannot inherit a guest slot",
                 "[steam][lobby][infrastructure]")
{
    Host();
    Connect();
    const auto stray = Net::MakeLink();
    const auto strayPort = stray->ListenLocal(1);
    REQUIRE(strayPort != 0);
    REQUIRE(stray->Connect(Net::LoopbackAddress(listener)) != 0);
    Until([&] {
        Net::LinkEvent event;
        while (stray->Poll(event))
            REQUIRE(event.Type == Kind::kConnect);
        stray->Flush();
        while (server->Poll(event))
        {
            REQUIRE(event.Type == Kind::kConnect);
            REQUIRE(server->PeerPort(event.Connection) == strayPort);
            CHECK(host.Account(strayPort) == 0);
            return true;
        }
        server->Flush();
        return false;
    });

    FakeSteam other(hub, otherId);
    const auto stranger = other.Connect(hostId);
    const auto duplicate = ben.Connect(hostId);
    REQUIRE(stranger != 0);
    REQUIRE(duplicate != 0);
    (void)host.Update(now++);
    CHECK(host.Update(now++).closed.empty());
    const auto rejected = other.Poll();
    REQUIRE(rejected.Connected == std::vector<SteamPort::Connection>{stranger});
    CHECK(other.GetConnectionInfo(stranger).Peer == hostId);
    REQUIRE(rejected.Closed.size() == 1);
    CHECK(rejected.Closed.front().first == stranger);
    const auto second = ben.Poll();
    REQUIRE(second.Closed.size() == 1);
    CHECK(second.Closed.front().first == duplicate);
    CHECK(host.Account(hostEnd) == guestId);
    host.Disconnect(strayPort);
    CHECK(host.Account(hostEnd) == guestId);
    host.Disconnect(hostEnd);
    CHECK(host.Account(hostEnd) == 0);
    CHECK(host.Ready());
    (void)guest.Update(now++);
    CHECK(guest.Update(now++).closed.size() == 1);
    CHECK(guest.Failed());
}

TEST_CASE_METHOD(Rooms, "Disconnecting one Steam port preserves the other guest's authenticated ENet route",
                 "[steam][lobby][infrastructure]")
{
    Host();
    Connect();
    FakeSteam other(hub, otherId);
    const auto link = Net::MakeLink();
    SteamRoom room(other);
    REQUIRE(room.Join(lobby, link->ListenLocal(1)));
    (void)room.Update(now++);
    (void)room.Update(now++);
    (void)host.Update(now++);
    const auto joined = room.Update(now++);
    REQUIRE(joined.opened);
    REQUIRE(link->Connect(Net::LoopbackAddress(joined.opened->port)) != 0);
    uint16_t otherEnd{};
    Until([&] {
        (void)host.Update(now);
        (void)room.Update(now++);
        Net::LinkEvent event;
        while (link->Poll(event))
            REQUIRE(event.Type == Kind::kConnect);
        while (server->Poll(event))
        {
            REQUIRE(event.Type == Kind::kConnect);
            otherEnd = server->PeerPort(event.Connection);
        }
        link->Flush();
        server->Flush();
        host.Flush();
        room.Flush();
        return otherEnd != 0;
    });
    REQUIRE(otherEnd != hostEnd);
    REQUIRE(host.Account(otherEnd) == otherId);
    host.Disconnect(hostEnd);
    CHECK(host.Account(hostEnd) == 0);
    CHECK(host.Account(otherEnd) == otherId);
    CHECK(room.Update(now++).closed.empty());
    CHECK(room.Ready());
}

TEST_CASE_METHOD(Rooms, "Leaving the lobby revokes a live Steam port and losing the owner ends a guest room",
                 "[steam][lobby][infrastructure]")
{
    const bool ownerLeaves = GENERATE(false, true);
    Host();
    Connect();
    auto& room = ownerLeaves ? guest : host;
    auto& leaving = ownerLeaves ? ana : ben;
    const auto port = ownerLeaves ? guestEnd : hostEnd;
    leaving.LeaveLobby(lobby);
    const auto result = room.Update(now++);
    REQUIRE(result.closed.size() == 1);
    CHECK(result.closed.front().port == port);
    CHECK(room.Account(port) == 0);
    CHECK(room.Failed() == ownerLeaves);
}

TEST_CASE_METHOD(Rooms, "Steam lobby and connection deadlines reject late results and a new attempt can connect",
                 "[steam][lobby][req:features/session:R6]")
{
    Host();
    REQUIRE(guest.Join(lobby, source));
    (void)guest.Update(0);
    CHECK_FALSE(guest.Update(30000).opened);
    REQUIRE(guest.Failed());
    CHECK_FALSE(ana.IsLobbyMember(lobby, guestId));

    now = 40000;
    Dial();
    (void)host.Update(now++);
    now += 30000;
    CHECK_FALSE(guest.Update(now++).opened);
    REQUIRE(guest.Failed());
    CHECK(guest.GetStatus().reason.find("timed out") != std::string::npos);
    CHECK_FALSE(ana.IsLobbyMember(lobby, guestId));
    CHECK(host.Update(now++).closed.empty());
    CHECK(host.Ready());
    Open();
}

TEST_CASE_METHOD(Rooms, "Stopping during a request or after acceptance cancels the old attempt without a stale open",
                 "[steam][lobby][infrastructure]")
{
    REQUIRE(host.Host(listener));
    (void)host.Update(now++);
    host.Stop();
    Host();
    Dial();
    (void)host.Update(now++);
    guest.Stop();
    CHECK_FALSE(guest.Update(now++).opened);
    CHECK(host.Update(now++).closed.empty());
    CHECK_FALSE(ana.IsLobbyMember(lobby, guestId));
    Open();
    host.Stop();
    host.Stop();
    CHECK(host.GetStatus().state == State::Idle);
    CHECK_FALSE(host.Invite(guestId));
}
