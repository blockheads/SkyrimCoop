#pragma once

#include <Values/ActorWhereabouts.h>

#include <unordered_map>

#include <network/ENetInterface.h>
#include <Messages/MountMessages.h>
#include <Messages/SessionMessages.h>
#include <Values/RecordPart.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <vector>

struct HostCharacters;
struct HostHolds;
struct HostNetwork;
struct HostPlayers;
struct HostRouter;

// Who rides a mount: one rider, from its ride's hold until the ride ends, and its passengers. Kept in the
// character table (HostCharacters::SeatsOf, ForEachCharacter), so the table's order is the rides' order.
struct RideSeats
{
    uint32_t Rider{};
    // In boarding order: the first drives next.
    std::vector<uint32_t> Passengers;
};

// Rides on the host: a ride is a hold on its horse (its rider's game simulates it); passengers board a horse another
// player drives, and the first drives on when its rider gets off or leaves.
struct HostRides
{
    using ConnectionId_t = Net::ConnectionId_t;

    // Registers its rules with aRouter, and the ride's hold rule with aHolds.
    HostRides(HostRouter& aRouter, HostNetwork& aNetwork, const HostPlayers& acPlayers, HostCharacters& aCharacters, HostHolds& aHolds) noexcept;

    ~HostRides() noexcept = default;
    NO_COPY_MOVE(HostRides);

    // A rider's Ride part (RidePart) names a horse the host gave it a seat on (OnBoard), or none.
    [[nodiscard]] bool RideGranted(uint32_t aRider, const RecordPart& acPart) const noexcept;
    // Who rides what, to a game that just got the riders' and mounts' spawns.
    void SendRides(ConnectionId_t aPlayer) const noexcept;
    // A character gone: a mount it rode goes back to the host; a passenger leaves its list.
    void Removed(uint32_t aSessionId) noexcept;
    // A player gone: each mount its game holds for its rider aRider goes on the same way.
    void PlayerLeft(ConnectionId_t aPlayer, uint32_t aRider) noexcept;

private:
    // Its rider got off: where it left the mount is kept for its hold's end, which ends the ride.
    void OnMount(const MountRequest& acRequest, ConnectionId_t aSender) const noexcept;
    void OnDismount(const DismountRequest& acRequest, ConnectionId_t aSender) noexcept;
    // A player got on a horse another player drives: a passenger, its copy seated on every other game.
    void OnBoard(const BoardRequest& acRequest, ConnectionId_t aSender) noexcept;
    void OnUnboard(const UnboardRequest& acRequest, ConnectionId_t aSender) noexcept;
    // The ride ends, every game told; aRelease: the mount is the host's again at once (its rider gone).
    void EndRide(uint32_t aMountId, uint32_t aRiderId, bool aRelease) noexcept;
    void SendUnboard(uint32_t aRiderId, uint32_t aMountId, ConnectionId_t aSender) noexcept;

    HostNetwork& m_network;
    const HostPlayers& m_players;
    HostCharacters& m_characters;
    HostHolds& m_holds;
    std::unordered_map<uint32_t, ActorWhereabouts> m_left; // mount -> where its rider's game left it, until its ride ends
};
