#include <catch2/catch.hpp>
#include <fake/FakeSteam.h>
#include <join/Tunnel.h>
#include <network/Link.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <thread>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
using Connection = SteamPort::Connection;
constexpr SteamPort::SteamId hostId = 76561198000000001ULL;
constexpr SteamPort::SteamId guestId = 76561198000000002ULL;
constexpr SteamPort::SteamId thirdId = 76561198000000003ULL;

void Until(auto aDone)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!aDone())
    {
        if (std::chrono::steady_clock::now() >= deadline)
            FAIL("Timed out waiting for loopback ENet through the Steam tunnel");
        std::this_thread::yield();
    }
}

void Closed(SteamPort& aSteam, Connection aHandle,
            SteamPort::CloseReason aReason = SteamPort::CloseReason::ClosedByOther)
{
    const auto events = aSteam.Poll();
    CHECK(events.User == aSteam.GetUserId());
    REQUIRE(events.Closed.size() == 1);
    CHECK(events.Closed.front().first == aHandle);
    CHECK(events.Closed.front().second == aReason);
}

struct SteamLine
{
    SteamHub hub;
    FakeSteam host{hub, hostId, "Ana"};
    FakeSteam guest{hub, guestId, "Ben"};
    Connection incoming{}, outgoing{};

    void Dial()
    {
        REQUIRE(host.Listen());
        outgoing = guest.Connect(hostId);
        REQUIRE(outgoing != 0);
        const auto events = host.Poll();
        REQUIRE(events.Incoming.size() == 1);
        incoming = events.Incoming.front();
        CHECK(host.GetConnectionInfo(incoming).Peer == 0);
        CHECK(guest.GetConnectionInfo(outgoing).Peer == 0);
    }

    void Connect()
    {
        Dial();
        REQUIRE(host.Accept(incoming));
        CHECK_FALSE(host.Accept(incoming));
        CHECK(host.GetConnectionInfo(incoming).Peer == 0);
        REQUIRE(host.Poll().Connected == std::vector<Connection>{incoming});
        REQUIRE(guest.Poll().Connected == std::vector<Connection>{outgoing});
        REQUIRE(host.GetConnectionInfo(incoming).Peer == guestId);
        REQUIRE(guest.GetConnectionInfo(outgoing).Peer == hostId);
    }
};
} // namespace

TEST_CASE_METHOD(SteamLine, "Steam queues an accepted invite and tracks the lobby separately from P2P",
                 "[steam][transport][infrastructure]")
{
    FakeSteam third(hub, thirdId);
    FakeSteam duplicate(hub, guestId);
    CHECK_FALSE(duplicate.IsReady());
    REQUIRE(host.CreatePrivateLobby(2));
    CHECK_FALSE(host.CreatePrivateLobby(2));
    CHECK_FALSE(host.PollLobbyRequest().Done);
    const auto lobby = host.PollLobbyRequest().Lobby;
    REQUIRE(lobby != 0);
    REQUIRE(host.SetLobbyData(lobby, "protocol", "8"));
    REQUIRE(host.InviteToLobby(lobby, guestId));
    REQUIRE(guest.invites.size() == 1);
    CHECK(guest.invites.front().second == hostId);
    CHECK(guest.Poll().JoinRequests.empty());
    guest.ChooseJoin(guest.invites.front().first);
    REQUIRE(guest.Poll().JoinRequests == std::vector<SteamPort::SteamId>{lobby});
    CHECK(guest.Poll().JoinRequests.empty());
    REQUIRE(guest.JoinLobby(lobby));
    CHECK_FALSE(guest.PollLobbyRequest().Done);
    CHECK_FALSE(host.IsLobbyMember(lobby, guestId));
    REQUIRE(guest.PollLobbyRequest().Lobby == lobby);
    CHECK(guest.GetLobbyOwner(lobby) == hostId);
    CHECK(host.IsLobbyMember(lobby, guestId));
    CHECK_FALSE(guest.SetLobbyData(lobby, "protocol", "9"));
    CHECK(guest.GetLobbyData(lobby, "protocol") == "8");

    REQUIRE(host.InviteToLobby(lobby, thirdId));
    REQUIRE(third.JoinLobby(lobby));
    CHECK_FALSE(third.PollLobbyRequest().Done);
    const auto refused = third.PollLobbyRequest();
    CHECK(refused.Done);
    CHECK(refused.Lobby == 0);
    CHECK(refused.Reason == SteamPort::LobbyError::Full);
    REQUIRE(host.Listen());
    const auto attempt = third.Connect(hostId);
    const auto events = host.Poll();
    REQUIRE(events.Incoming.size() == 1);
    const auto other = events.Incoming.front();
    REQUIRE(host.Accept(other));
    REQUIRE(host.Poll().Connected == std::vector<Connection>{other});
    CHECK(host.GetConnectionInfo(other).Peer == thirdId);
    CHECK_FALSE(host.IsLobbyMember(lobby, thirdId));
    host.Close(other);
    Closed(third, attempt);

    host.LeaveLobby(lobby);
    CHECK(guest.GetLobbyOwner(lobby) == guestId);
    CHECK_FALSE(guest.IsLobbyMember(lobby, hostId));
    REQUIRE(third.JoinLobby(lobby));
    third.LeaveLobby(0);
    CHECK_FALSE(third.PollLobbyRequest().Done);
    CHECK_FALSE(guest.IsLobbyMember(lobby, thirdId));
}

TEST_CASE_METHOD(SteamLine, "Steam refusal, link loss and listener shutdown close only their own handles",
                 "[steam][transport][infrastructure]")
{
    const auto absent = guest.Connect(hostId);
    REQUIRE(absent != 0);
    Closed(guest, absent, SteamPort::CloseReason::Lost);
    Dial();
    host.Close(incoming);
    Closed(guest, outgoing);
    CHECK_FALSE(host.Accept(incoming));
    Connect();
    const auto old = outgoing;
    guest.Drop(outgoing);
    Closed(host, incoming, SteamPort::CloseReason::Lost);
    Closed(guest, outgoing, SteamPort::CloseReason::Lost);
    CHECK(host.Poll().Closed.empty());
    CHECK(guest.Poll().Closed.empty());
    CHECK(guest.GetConnectionInfo(old).Peer == 0);
    Connect();
    guest.Close(old);
    REQUIRE(guest.GetConnectionInfo(outgoing).Peer == hostId);
    host.StopListening();
    Closed(guest, outgoing);
    CHECK(host.GetConnectionInfo(incoming).Peer == 0);
}

TEST_CASE_METHOD(SteamLine, "Steam delivers the final owned bytes through the close poll and then retires the account",
                 "[steam][transport][infrastructure]")
{
    Connect();
    std::array<uint8_t, 2> bytes{0, 1};
    REQUIRE(guest.Send(outgoing, bytes.data(), bytes.size(), true));
    bytes.back() = 2;
    REQUIRE(guest.Send(outgoing, bytes.data(), bytes.size(), true));
    bytes.back() = 3;
    guest.Close(outgoing);
    Closed(host, incoming);
    CHECK(host.GetConnectionInfo(incoming).Peer == guestId);
    CHECK_FALSE(host.Send(incoming, bytes.data(), bytes.size(), true));
    const std::vector<std::vector<uint8_t>> expected{{0, 1}, {0, 2}};
    CHECK(host.Receive(incoming) == expected);
    CHECK(host.Receive(incoming).empty());
    CHECK(host.Poll().Closed.empty());
    CHECK(host.GetConnectionInfo(incoming).Peer == 0);
}

TEST_CASE_METHOD(SteamLine, "A game can disappear between acceptance and the other game's first connected poll",
                 "[steam][transport][infrastructure]")
{
    REQUIRE(host.Listen());
    {
        FakeSteam other(hub, thirdId);
        const auto caller = other.Connect(hostId);
        const auto events = host.Poll();
        REQUIRE(events.Incoming.size() == 1);
        incoming = events.Incoming.front();
        REQUIRE(host.Accept(incoming));
        REQUIRE(other.Poll().Connected == std::vector<Connection>{caller});
        const uint8_t last = 83;
        REQUIRE(other.Send(caller, &last, 1, true));
    }
    FakeSteam replacement(hub, thirdId);
    const auto events = host.Poll();
    REQUIRE(events.Connected == std::vector<Connection>{incoming});
    REQUIRE(events.Closed.size() == 1);
    CHECK(events.Closed.front().first == incoming);
    CHECK(host.GetConnectionInfo(incoming).Peer == thirdId);
    const std::vector<std::vector<uint8_t>> expected{{83}};
    CHECK(host.Receive(incoming) == expected);
    CHECK(replacement.Poll().Closed.empty());
    CHECK(host.Poll().Closed.empty());
    CHECK(host.GetConnectionInfo(incoming).Peer == 0);
}

TEST_CASE_METHOD(SteamLine, "A tunnel accepts only its Steam account, connection and prebound UDP source",
                 "[steam][transport][infrastructure]")
{
    Connect();
    Net::LoopbackPort enet, foreign;
    REQUIRE(enet.Open());
    REQUIRE(foreign.Open());
    Tunnel tunnel(host);
    CHECK_FALSE(tunnel.Open(incoming, thirdId, enet.Port()));
    CHECK_FALSE(tunnel.Open(incoming, guestId, 0));
    REQUIRE(tunnel.Open(incoming, guestId, enet.Port()));
    CHECK_FALSE(tunnel.Open(incoming, guestId, foreign.Port()));
    CHECK(tunnel.Account() == guestId);

    const std::array<uint8_t, 2> bad{7, 8};
    const std::array<uint8_t, 2> good{4, 5};
    REQUIRE(foreign.SendTo(tunnel.Port(), bad.data(), bad.size()));
    REQUIRE(enet.SendTo(tunnel.Port(), good.data(), good.size()));
    REQUIRE(foreign.SendTo(tunnel.Port(), bad.data(), bad.size()));
    Until([&] {
        REQUIRE(tunnel.Poll());
        const auto messages = guest.Receive(outgoing);
        if (messages.empty())
            return false;
        const std::vector<uint8_t> expected{Tunnel::kDatagram, 4, 5};
        REQUIRE(messages.size() == 1);
        CHECK(messages.front() == expected);
        return true;
    });

    CHECK_FALSE(tunnel.Forward(incoming, {}));
    CHECK_FALSE(tunnel.Forward(incoming, std::array<uint8_t, 1>{Tunnel::kDatagram}));
    CHECK_FALSE(tunnel.Forward(incoming, std::array<uint8_t, 2>{0, 7}));
    std::vector<uint8_t> frame(ENET_PROTOCOL_MAXIMUM_MTU + 2, 0xff);
    frame.front() = Tunnel::kDatagram;
    CHECK_FALSE(tunnel.Forward(incoming, frame));
    frame.pop_back();
    CHECK_FALSE(tunnel.Forward(outgoing, frame));
    REQUIRE(guest.Send(outgoing, frame.data(), frame.size(), false));
    guest.Close(outgoing);
    Closed(host, incoming);
    const auto final = host.Receive(incoming);
    REQUIRE(final.size() == 1);
    REQUIRE(tunnel.Forward(incoming, final.front()));
    Until([&] {
        const auto packets = enet.Receive();
        if (packets.empty())
            return false;
        REQUIRE(packets.size() == 1);
        CHECK(packets.front().From == tunnel.Port());
        CHECK(std::ranges::equal(packets.front().Data, std::span(frame).subspan(1)));
        return true;
    });
    CHECK(foreign.Receive().empty());
    tunnel.Close();
    tunnel.Close();
    CHECK(tunnel.Port() == 0);
    CHECK(tunnel.Account() == 0);
    CHECK_FALSE(tunnel.Poll());
    CHECK_FALSE(tunnel.Forward(incoming, frame));
}

TEST_CASE_METHOD(SteamLine, "Real ENet through two Steam tunnels recovers a lost fragment and preserves reliable order",
                 "[steam][transport][infrastructure]")
{
    Connect();
    REQUIRE(Net::LinkMakerSlot().load() == nullptr);
    const auto server = Net::MakeLink();
    const auto dialer = Net::MakeLink();
    const auto listener = server->ListenLocal(1);
    // ListenLocal returns the bound port of the same ENet host that OpenLocal creates.
    const auto source = dialer->ListenLocal(1);
    REQUIRE(listener != 0);
    REQUIRE(source != 0);
    Tunnel hostEnd(host);
    REQUIRE(hostEnd.Open(incoming, guestId, listener));
    {
        Tunnel guestEnd(guest);
        REQUIRE(guestEnd.Open(outgoing, hostId, source));
        const auto toHost = dialer->Connect(Net::LoopbackAddress(guestEnd.Port()));
        REQUIRE(toHost != 0);
        Net::ConnectionId_t toGuest{};
        bool connected = false;
        const auto pump = [&] {
            server->Flush();
            dialer->Flush();
            REQUIRE(hostEnd.Poll());
            REQUIRE(guestEnd.Poll());
            for (const auto& message : host.Receive(incoming))
            {
                REQUIRE(message.size() <= 1151); // ENet's 1150 byte datagram plus its kind.
                REQUIRE(hostEnd.Forward(incoming, message));
            }
            for (const auto& message : guest.Receive(outgoing))
            {
                REQUIRE(message.size() <= 1151); // ENet's 1150 byte datagram plus its kind.
                REQUIRE(guestEnd.Forward(outgoing, message));
            }
        };

        using Kind = Net::LinkEvent::Kind;
        Until([&] {
            Net::LinkEvent event;
            while (dialer->Poll(event))
            {
                REQUIRE(event.Type == Kind::kConnect);
                REQUIRE(event.Connection == toHost);
                REQUIRE(dialer->PeerPort(toHost) == guestEnd.Port());
                connected = true;
            }
            while (server->Poll(event))
            {
                REQUIRE(event.Type == Kind::kConnect);
                toGuest = event.Connection;
                REQUIRE(server->PeerPort(toGuest) == hostEnd.Port());
                CHECK(hostEnd.Account() == guestId);
            }
            pump();
            return connected && toGuest != 0;
        });

        std::vector<uint8_t> request(2 * ENET_PROTOCOL_MAXIMUM_MTU + 1, 0x5a);
        request.front() = 1;
        request.back() = 0;
        const std::array<uint8_t, 2> tail{0, 42};
        const std::array<uint8_t, 3> reply{0xff, 0, 9};
        // Lose one large data fragment while letting small acknowledgements through.
        guest.dropNextUnreliableAtLeast = ENET_PROTOCOL_MINIMUM_MTU;
        REQUIRE(dialer->CanSendBackground(toHost));
        REQUIRE(dialer->Send(toHost, request.data(), static_cast<uint32_t>(request.size()), true));
        // Even before its first send, a fragmented reliable packet must hold off a world upload.
        CHECK_FALSE(dialer->CanSendBackground(toHost));
        REQUIRE(dialer->Send(toHost, tail.data(), tail.size(), true));
        pump();
        int received = 0;
        Until([&] {
            Net::LinkEvent event;
            while (server->Poll(event))
            {
                REQUIRE(event.Type == Kind::kReceive);
                REQUIRE(event.Connection == toGuest);
                ++received;
                if (received == 1)
                    REQUIRE(std::ranges::equal(event.Data, request));
                else
                {
                    REQUIRE(received == 2);
                    REQUIRE(std::ranges::equal(event.Data, tail));
                    REQUIRE(server->Send(toGuest, reply.data(), reply.size(), true));
                }
            }
            while (dialer->Poll(event))
            {
                REQUIRE(event.Type == Kind::kReceive);
                REQUIRE(event.Connection == toHost);
                REQUIRE(std::ranges::equal(event.Data, reply));
                return true;
            }
            pump();
            return false;
        });
        CHECK(received == 2);
        CHECK(guest.dropNextUnreliableAtLeast == 0);
    }
    Closed(host, incoming);
    CHECK(host.Poll().Closed.empty());
    CHECK_FALSE(hostEnd.Poll());
    CHECK(hostEnd.Port() == 0);
}
