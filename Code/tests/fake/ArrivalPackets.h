#pragma once
#include <Wire/NotifyMessageFactory.h>
#include <fake/Party.h>

namespace Coop::Tests
{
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
