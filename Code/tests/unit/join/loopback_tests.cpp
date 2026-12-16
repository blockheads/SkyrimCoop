#include <Link.h>
#include <LoopbackPort.h>
#include <algorithm>
#include <array>
#include <catch2/catch.hpp>
#include <chrono>
#include <thread>
#include <vector>

namespace
{
void PollUntil(auto aDone)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!aDone())
    {
        if (std::chrono::steady_clock::now() >= deadline)
            FAIL("Timed out waiting for IPv4 loopback traffic");
        std::this_thread::yield();
    }
}
} // namespace

TEST_CASE("A closed tunnel cannot send or retain queued datagrams across a reopen", "[join][loopback]")
{
    Net::LoopbackPort port, sender;
    REQUIRE(sender.Open());
    const uint8_t byte = 42;
    CHECK_FALSE(port.IsOpen());
    CHECK(port.Port() == 0);
    CHECK(port.Receive().empty());
    CHECK_FALSE(port.SendTo(sender.Port(), &byte, 1));

    REQUIRE(port.Open());
    REQUIRE(port.IsOpen());
    REQUIRE(port.Port() != sender.Port());
    REQUIRE(sender.SendTo(port.Port(), &byte, 1));
    REQUIRE(port.Open());
    CHECK(port.Receive().empty());
    port.Close();
    port.Close();
    CHECK_FALSE(port.IsOpen());
    CHECK(port.Port() == 0);
    CHECK_FALSE(port.SendTo(sender.Port(), &byte, 1));
}

TEST_CASE("A tunnel preserves source ports, datagram boundaries and every byte through the ENet MTU",
          "[join][loopback]")
{
    Net::LoopbackPort first, second, receiver;
    REQUIRE(first.Open());
    REQUIRE(second.Open());
    REQUIRE(receiver.Open());
    REQUIRE(first.Port() != second.Port());
    const std::vector<uint8_t> oneByte{0};
    std::vector<uint8_t> full(ENET_PROTOCOL_MAXIMUM_MTU, 0xff);
    full.front() = 1;
    full.back() = 2;
    CHECK_FALSE(first.SendTo(0, oneByte.data(), oneByte.size()));
    CHECK_FALSE(first.SendTo(receiver.Port(), nullptr, 1));
    CHECK_FALSE(first.SendTo(receiver.Port(), oneByte.data(), 0));
    const std::vector<uint8_t> oversized(full.size() + 1);
    CHECK_FALSE(first.SendTo(receiver.Port(), oversized.data(), oversized.size()));

    REQUIRE(first.SendTo(receiver.Port(), oneByte.data(), oneByte.size()));
    REQUIRE(second.SendTo(receiver.Port(), full.data(), full.size()));
    bool gotSmall = false, gotFull = false;
    PollUntil([&] {
        for (const auto& packet : receiver.Receive())
        {
            if (packet.From == first.Port())
            {
                REQUIRE_FALSE(gotSmall);
                REQUIRE(packet.Data == oneByte);
                gotSmall = true;
            }
            else
            {
                REQUIRE(packet.From == second.Port());
                REQUIRE_FALSE(gotFull);
                REQUIRE(packet.Data == full);
                gotFull = true;
            }
        }
        return gotSmall && gotFull;
    });
    CHECK(receiver.Receive().empty());
}

TEST_CASE("The local transport uses only 127.0.0.1", "[join][loopback]")
{
    const auto address = Net::LoopbackAddress(12345);
    REQUIRE(address.type == ENET_ADDRESS_TYPE_IPV4);
    const std::array<uint8_t, 4> expected{127, 0, 0, 1};
    CHECK(std::ranges::equal(address.host.v4, expected));
    CHECK(address.port == 12345);
    CHECK(Net::LoopbackAddress(0).port == 0);
}

TEST_CASE("One drain skips both oversized and truncated datagrams and keeps the next packet", "[join][loopback]")
{
    Net::LoopbackPort receiver;
    REQUIRE(receiver.Open());
    // Bypass the tunnel's send limit to exercise its receive limit independently.
    const auto address = Net::LoopbackAddress(receiver.Port());
    const auto sender = enet_socket_create(address.type, ENET_SOCKET_TYPE_DATAGRAM);
    REQUIRE(sender != ENET_SOCKET_NULL);
    const auto local = Net::LoopbackAddress(0);
    if (enet_socket_bind(sender, &local) < 0)
    {
        enet_socket_destroy(sender);
        FAIL("Could not bind the oversized datagram sender to IPv4 loopback");
    }
    const auto source = Net::BoundLoopbackPort(sender);
    std::array<uint8_t, ENET_PROTOCOL_MAXIMUM_MTU + 2> bytes{};
    ENetBuffer buffer{};
    buffer.data = bytes.data();
    buffer.dataLength = bytes.size() - 1;
    const int oversized = enet_socket_send(sender, &address, &buffer, 1);
    // Exceed even the guard byte so Winsock reports WSAEMSGSIZE.
    buffer.dataLength = bytes.size();
    const int truncated = enet_socket_send(sender, &address, &buffer, 1);
    bytes.front() = 42;
    buffer.dataLength = 1;
    const int valid = enet_socket_send(sender, &address, &buffer, 1);
    enet_socket_destroy(sender);
    REQUIRE(source != 0);
    REQUIRE(oversized == static_cast<int>(bytes.size()) - 1);
    REQUIRE(truncated == static_cast<int>(bytes.size()));
    REQUIRE(valid == 1);
    const auto packets = receiver.Receive();
    REQUIRE(packets.size() == 1);
    CHECK(packets.front().From == source);
    CHECK(packets.front().Data == std::vector<uint8_t>{42});
    CHECK(receiver.Receive().empty());
}

TEST_CASE("Two IPv4 tunnel ends carry a real ENet handshake, fragmented request and reply", "[join][loopback]")
{
    const auto host = Net::MakeLink();
    const auto guest = Net::MakeLink();
    const auto listener = host->ListenLocal(1);
    REQUIRE(listener != 0);
    REQUIRE(guest->OpenLocal(1));
    Net::LoopbackPort hostEnd, guestEnd;
    REQUIRE(hostEnd.Open());
    REQUIRE(guestEnd.Open());
    const auto outgoing = guest->Connect(Net::LoopbackAddress(guestEnd.Port()));
    REQUIRE(outgoing != 0);

    std::vector<uint8_t> request(ENET_PROTOCOL_MAXIMUM_MTU + 1, 0x5a);
    request.back() = 0;
    const std::array<uint8_t, 3> reply{0xff, 0, 1};
    Net::ConnectionId_t incoming{};
    uint16_t dialer{};
    bool answered = false;
    PollUntil([&] {
        Net::LinkEvent event;
        while (guest->Poll(event))
        {
            REQUIRE(event.Connection == outgoing);
            if (event.Type == Net::LinkEvent::Kind::kConnect)
            {
                REQUIRE(guest->PeerPort(outgoing) == guestEnd.Port());
                REQUIRE(guest->Send(outgoing, request.data(), static_cast<uint32_t>(request.size()), true));
            }
            else
            {
                REQUIRE(event.Type == Net::LinkEvent::Kind::kReceive);
                REQUIRE(std::ranges::equal(event.Data, reply));
                return true;
            }
        }
        guest->Flush();
        // Only the hop between tunnel ends substitutes for Steam. Learn the guest's UDP port on first contact.
        for (const auto& packet : guestEnd.Receive())
        {
            if (!dialer)
                dialer = packet.From;
            REQUIRE(packet.From == dialer);
            REQUIRE(hostEnd.SendTo(listener, packet.Data.data(), packet.Data.size()));
        }
        while (host->Poll(event))
        {
            if (event.Type == Net::LinkEvent::Kind::kConnect)
            {
                REQUIRE(incoming == 0);
                incoming = event.Connection;
                REQUIRE(host->PeerPort(incoming) == hostEnd.Port());
            }
            else
            {
                REQUIRE(event.Type == Net::LinkEvent::Kind::kReceive);
                REQUIRE(event.Connection == incoming);
                REQUIRE_FALSE(answered);
                REQUIRE(std::ranges::equal(event.Data, request));
                REQUIRE(host->Send(incoming, reply.data(), static_cast<uint32_t>(reply.size()), true));
                answered = true;
            }
        }
        host->Flush();
        for (const auto& packet : hostEnd.Receive())
        {
            REQUIRE(packet.From == listener);
            REQUIRE(guestEnd.SendTo(dialer, packet.Data.data(), packet.Data.size()));
        }
        return false;
    });
    CHECK(answered);
}

TEST_CASE("A frame leaves unpolled datagrams on the socket in order", "[join][loopback]")
{
    Net::LoopbackPort sender, receiver;
    REQUIRE(sender.Open());
    REQUIRE(receiver.Open());
    for (uint8_t byte : {1, 2, 3})
        REQUIRE(sender.SendTo(receiver.Port(), &byte, 1));
    REQUIRE(receiver.Receive(0).empty());
    uint8_t next = 1;
    PollUntil([&] {
        const auto batch = receiver.Receive(1);
        if (batch.empty())
            return false;
        REQUIRE(batch.size() == 1);
        CHECK(batch.front().Data == std::vector<uint8_t>{next});
        return ++next == 4;
    });
}
