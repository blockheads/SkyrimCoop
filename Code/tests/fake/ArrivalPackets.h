#pragma once
#include <Opcodes.h>
#include <Wire/Archive.h>
#include <Wire/NotifyMessageFactory.h>
#include <fake/Party.h>
#include <utility>

namespace Coop::Tests
{
// Count a specific request on Ben's connection while delivering every packet to the host.
inline unsigned DeliverGuestRequests(Game& aGuest, const Game& aHost, RequestOpcode aType, bool aReliable)
{
    unsigned count{};
    for (auto& packet : aGuest.Outgoing())
    {
        Wire::Buffer::Reader input(packet.bytes);
        WorldId stamp{};
        Wire::Read(input, stamp);
        REQUIRE(stamp == world);
        uint64_t opcode{};
        REQUIRE(input.ReadBits(opcode, sizeof(RequestOpcode) * 8));
        if (opcode == aType)
        {
            CHECK(packet.reliable == aReliable);
            ++count;
        }
        aHost.Bind(ben).Receive(std::move(packet.bytes));
    }
    return count;
}

inline auto ReadNotice(const Packet& aPacket)
{
    Wire::Buffer::Reader input(aPacket.bytes);
    WorldId stamp{};
    Wire::Read(input, stamp);
    REQUIRE(stamp == world);
    auto message = NotifyMessageFactory{}.Extract(input);
    REQUIRE(message);
    return message;
}

// A third arrival also announces itself to the existing guest. No other traffic is expected here.
inline void DeliverArrival(Game& aHost, const Game& aNewcomer)
{
    unsigned arrivals{};
    for (auto& packet : aHost.Outgoing())
    {
        if (packet.destination == cy)
        {
            aNewcomer.Bind(ana).Receive(std::move(packet.bytes));
            continue;
        }
        REQUIRE(packet.destination == ben);
        const auto message = ReadNotice(packet);
        const auto* change = MessageAs<NotifyPartyMember>(*message);
        REQUIRE(change);
        REQUIRE(change->arrived);
        REQUIRE(change->player == cy);
        ++arrivals;
    }
    REQUIRE(arrivals == 1);
}
} // namespace Coop::Tests
