#pragma once

#include <time/DateTime.h>
#include <network/ENetInterface.h>

#include <optional>
#include <NoCopyMove.h>

struct HostRouter;
struct HostTimeGame;
struct HostPlayers;
struct SetTimeCommandRequest;
struct TravelTimeRequest;

struct HostNetwork;

/**
 * @brief The session's time is the host's game clock. Peers run their own clock at its speed and
 * follow the host's when it jumps (sleep, wait, a set hour) or its speed changes.
 */
struct HostClock
{
    using ConnectionId_t = Net::ConnectionId_t;

    // Registers its rules with aRouter.
    HostClock(HostRouter& aRouter, HostNetwork& aNetwork, const HostPlayers& acPlayers, const HostTimeGame& acGame) noexcept;

    ~HostClock() noexcept = default;
    NO_COPY_MOVE(HostClock);

    // Every frame: tells peers when the host's clock left the one they run.
    void Update(uint64_t aTick) noexcept;
    void SendTime(ConnectionId_t aPlayer) const noexcept;

private:
    // Any player's: sets the host's clock, which everyone else then follows.
    void OnTravelTime(const TravelTimeRequest& acRequest, ConnectionId_t aSender) const noexcept;
    void OnSetTimeCommand(const SetTimeCommandRequest& acRequest, ConnectionId_t) const noexcept;

    HostNetwork& m_network;
    const HostPlayers& m_players;
    const HostTimeGame& m_game;
    // The clock peers run on, as of m_peersClockTick.
    std::optional<DateTime> m_peersClock;
    uint64_t m_peersClockTick{};
};
