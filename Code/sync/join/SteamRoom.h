#pragma once

#include <NoCopyMove.h>
#include <join/RoomTypes.h>
#include <join/SteamPort.h>
#include <join/Tunnel.h>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Coop
{
// One game thread. The caller owns the local ENet link and keeps it bound until Stop.
class SteamRoom
{
  public:
    using State = RoomState;
    struct Status
    {
        State state{};
        uint64_t lobby{};
        uint64_t owner{};
        std::string reason;
    };
    struct Endpoint
    {
        uint16_t port{};
        uint64_t account{};
    };
    struct Closed
    {
        uint16_t port{};
        uint64_t account{};
        std::string reason;
    };
    struct Events
    {
        std::vector<uint64_t> joinRequests;
        std::optional<Endpoint> opened; // Guest only. Dial this loopback port once.
        std::vector<Closed> closed;
    };

    explicit SteamRoom(SteamPort& aSteam) : m_steam(aSteam)
    {
    }
    ~SteamRoom();
    NO_COPY_MOVE(SteamRoom);
    [[nodiscard]] bool Host(uint16_t aLocalPort);
    [[nodiscard]] bool Join(uint64_t aLobby, uint16_t aLocalPort);
    void Stop();
    [[nodiscard]] bool Invite(uint64_t aSteamFriend);
    // Update before servicing ENet, including while idle. A Steam close is reported on the next
    // update so the link can consume its last datagrams. Flush after flushing ENet.
    [[nodiscard]] Events Update(uint64_t aNowMs);
    void Flush();
    [[nodiscard]] uint64_t LocalAccount() const
    {
        return m_user;
    }
    [[nodiscard]] uint64_t Account(uint16_t aPeerPort) const;
    [[nodiscard]] bool CanSendBackground(uint16_t aPeerPort) const;
    // Host only, after ENet reports a completed disconnect or timeout.
    void Disconnect(uint16_t aPeerPort);
    [[nodiscard]] const Status& GetStatus() const
    {
        return m_status;
    }
    [[nodiscard]] bool Ready() const
    {
        return m_status.state == State::Hosting || m_status.state == State::Connected;
    }
    [[nodiscard]] bool Failed() const
    {
        return m_status.state == State::Failed;
    }

  private:
    using Connection = SteamPort::Connection;
    struct Route
    {
        Route(SteamPort& aSteam, uint64_t aStarted) : tunnel(aSteam), started(aStarted)
        {
        }
        Tunnel tunnel;
        uint64_t started;
        Endpoint endpoint; // Pin the account at Connected. Only a verified member gets a port.
        std::string closing;
    };
    using Routes = std::map<Connection, Route>;

    [[nodiscard]] bool Begin(uint16_t aLocalPort);
    [[nodiscard]] Routes::const_iterator ByPort(uint16_t aPort) const;
    void Fail(std::string aReason);
    void LobbyResult(uint64_t aNowMs);
    void Open(Connection aHandle, Route& aRoute, Events& aEvents);
    void Remove(Connection aHandle);
    void Retire(Events& aEvents);

    SteamPort& m_steam;
    Status m_status;
    uint64_t m_user{};
    uint16_t m_localPort{};
    bool m_launchRead{};
    std::optional<uint64_t> m_started;
    Routes m_routes;
};
} // namespace Coop
