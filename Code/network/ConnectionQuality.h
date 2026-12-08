#pragma once

#include "ENetInterface.h"
#include <cstdint>
#include <enet6/enet.h>

namespace Net
{
struct WireTotals
{
    uint32_t SentBytes{}, ReceivedBytes{}, SentPackets{}, ReceivedPackets{};
};
inline WireTotals ReadTotals(const ENetHost* acpHost) noexcept
{
    if (!acpHost)
        return {};
    return {acpHost->totalSentData, acpHost->totalReceivedData, acpHost->totalSentPackets,
            acpHost->totalReceivedPackets};
}

// ENet's current estimates, not cumulative loss counters. Valid only while connected.
struct ConnectionQuality
{
    ConnectionId_t Connection{};
    uint32_t RoundTripMs{}, VariationMs{}, ReliableInFlight{}, QueuedReliable{};
    double LossPercent{};
};
// enet_list_size, which takes its list non-const.
[[nodiscard]] inline uint32_t ListSize(const ENetList& acList) noexcept
{
    uint32_t size = 0;
    for (const ENetListNode* cpNode = acList.sentinel.next; cpNode != &acList.sentinel; cpNode = cpNode->next)
        ++size;
    return size;
}
inline ConnectionQuality ReadQuality(ConnectionId_t aConnection, const ENetPeer& acPeer) noexcept
{
    return {aConnection,
            acPeer.roundTripTime,
            acPeer.roundTripTimeVariance,
            acPeer.reliableDataInTransit,
            ListSize(acPeer.outgoingSendReliableCommands),
            100.0 * acPeer.packetLoss / static_cast<double>(ENET_PEER_PACKET_LOSS_SCALE)};
}
} // namespace Net
