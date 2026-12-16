#include <join/SteamRoom.h>

#include <PartySize.h>
#include <join/rules/Lobby.h>
#include <join/rules/Steam.h>

#include <algorithm>
#include <utility>

namespace Coop
{
namespace
{
const std::string kProtocolKey = "skyrimcoop_protocol";

std::string CloseMessage(SteamPort::CloseReason aReason, bool aHosting)
{
    using Reason = SteamPort::CloseReason;
    switch (aReason)
    {
    case Reason::ClosedByOther:
        return aHosting ? "The guest closed the Steam connection." : "The host closed the Steam connection.";
    case Reason::Unverified:
        return "Steam could not verify the other player's account.";
    case Reason::AccountUnavailable:
        return "The Steam account is unavailable. Sign in again.";
    case Reason::Lost:
        return aHosting ? "The Steam connection to the guest was lost."
                        : "The Steam connection to the host was lost. Check that the host is still playing.";
    }
    return "The Steam connection closed.";
}
} // namespace

SteamRoom::~SteamRoom()
{
    Stop();
}

bool SteamRoom::Begin(uint16_t aLocalPort)
{
    if (m_status.state != State::Idle && !Failed())
        return false;
    m_status = {};
    m_user = m_steam.GetUserId();
    if (!m_user || !aLocalPort)
    {
        Fail(!m_user ? "Sign in to Steam to play together." : "Could not bind the local ENet port.");
        return false;
    }
    m_localPort = aLocalPort;
    return true;
}

bool SteamRoom::Host(uint16_t aLocalPort)
{
    if (!Begin(aLocalPort))
        return false;
    if (!m_steam.CreatePrivateLobby(kMaxPartyPlayers))
    {
        Fail("Steam could not start creating a lobby.");
        return false;
    }
    m_status.state = State::Creating;
    return true;
}

bool SteamRoom::Join(uint64_t aLobby, uint16_t aLocalPort)
{
    if (!Begin(aLocalPort))
        return false;
    if (!aLobby || !m_steam.JoinLobby(aLobby))
    {
        Fail("Steam refused the lobby invite. Ask the host for another invite.");
        return false;
    }
    m_status = {State::Joining, aLobby, 0, {}};
    return true;
}

void SteamRoom::Remove(Connection aHandle)
{
    // A successful Open transfers the handle to Tunnel. Until then the room owns it.
    if (!m_routes.at(aHandle).endpoint.port)
        m_steam.Close(aHandle);
    m_routes.erase(aHandle);
}

void SteamRoom::Stop()
{
    while (!m_routes.empty())
        Remove(m_routes.begin()->first);
    if (m_status.state == State::Hosting)
        m_steam.StopListening();
    if (m_status.state != State::Idle && !Failed())
        m_steam.LeaveLobby(m_status.lobby);
    m_status = {};
    m_started.reset();
    m_localPort = 0;
    m_user = 0;
}

void SteamRoom::Fail(std::string aReason)
{
    const auto lobby = m_status.lobby;
    Stop();
    m_status = {State::Failed, lobby, 0, std::move(aReason)};
}

bool SteamRoom::Invite(uint64_t aSteamFriend)
{
    const auto owner = m_status.lobby ? m_steam.GetLobbyOwner(m_status.lobby) : 0;
    return MayInvite(m_status.state, m_user, aSteamFriend, owner) &&
           m_steam.InviteToLobby(m_status.lobby, aSteamFriend);
}

SteamRoom::Routes::const_iterator SteamRoom::ByPort(uint16_t aPort) const
{
    if (!aPort)
        return m_routes.end();
    return std::ranges::find_if(m_routes, [aPort](const auto& aRow) { return aRow.second.tunnel.Port() == aPort; });
}

uint64_t SteamRoom::Account(uint16_t aPeerPort) const
{
    const auto it = ByPort(aPeerPort);
    // The endpoint can hold a candidate account while membership is pending.
    return it == m_routes.end() ? 0 : it->second.tunnel.Account();
}

SteamPort::ConnectionStatus SteamRoom::StatusFor(uint16_t aPeerPort) const
{
    const auto it = ByPort(aPeerPort);
    return it == m_routes.end() ? SteamPort::ConnectionStatus{} : m_steam.GetConnectionStatus(it->first);
}

void SteamRoom::Disconnect(uint16_t aPeerPort)
{
    const auto it = ByPort(aPeerPort);
    if (m_status.state != State::Hosting || it == m_routes.end() || !it->second.closing.empty())
        return;
    // ENet has already queued its last ACK on loopback. Forward it before releasing this one tunnel.
    (void)m_routes.at(it->first).tunnel.Poll();
    Remove(it->first);
}

void SteamRoom::LobbyResult(uint64_t aNowMs)
{
    if (!m_started)
        m_started = aNowMs;
    if (LobbyTimedOut(*m_started, aNowMs))
        return Fail("Steam did not answer the lobby request. Try again.");
    const auto result = m_steam.PollLobbyRequest();
    if (!result.Done)
        return;
    const bool host = m_status.state == State::Creating;
    if (!result.Lobby)
    {
        if (result.Reason == SteamPort::LobbyError::Full)
            return Fail("The Steam lobby is full.");
        if (result.Reason == SteamPort::LobbyError::Missing)
            return Fail("The Steam lobby no longer exists. Ask the host for another invite.");
        if (result.Reason == SteamPort::LobbyError::Denied)
            return Fail("Steam declined the lobby request. Ask the host for another invite.");
        return Fail("Steam could not complete the lobby request. Try again.");
    }
    const auto requested = std::exchange(m_status.lobby, result.Lobby);
    if (!host && requested != result.Lobby)
        return Fail("Steam returned a different lobby.");
    m_status.owner = m_steam.GetLobbyOwner(result.Lobby);
    if (!ValidLobbyOwner(m_user, m_status.owner, host) || !m_steam.IsLobbyMember(result.Lobby, m_user))
        return Fail("Steam could not verify the lobby owner and membership.");
    if (host)
    {
        if (!m_steam.SetLobbyData(result.Lobby, kProtocolKey, LobbyProtocol()) || !m_steam.Listen())
            return Fail("Steam could not publish the lobby protocol or listen for friends.");
        m_status.state = State::Hosting;
        return;
    }

    if (m_steam.GetLobbyData(result.Lobby, kProtocolKey) != LobbyProtocol())
        return Fail("The lobby does not use SkyrimCoop protocol " + LobbyProtocol() +
                    ". Check that both games have the same mod version.");
    const auto handle = m_steam.Connect(m_status.owner);
    if (!handle)
        return Fail("Steam could not connect to the lobby owner.");
    m_routes.try_emplace(handle, m_steam, *m_started);
    m_status.state = State::Connecting;
}

void SteamRoom::Open(Connection aHandle, Route& aRoute, Events& aEvents)
{
    const auto account = m_steam.GetConnectionInfo(aHandle).Peer;
    if (!account || (aRoute.endpoint.account && aRoute.endpoint.account != account))
    {
        aRoute.closing = CloseMessage(SteamPort::CloseReason::Unverified, m_status.state == State::Hosting);
        return;
    }
    const auto owner = m_steam.GetLobbyOwner(m_status.lobby);
    const bool duplicate = !aRoute.endpoint.account && std::ranges::any_of(m_routes, [account](const auto& aRow) {
        return aRow.second.endpoint.account == account;
    });
    const bool member = owner && m_steam.IsLobbyMember(m_status.lobby, account);
    const auto action = PlanTunnel(m_user, m_status.owner, owner, account, member, duplicate);
    if (action == TunnelAction::OwnerChanged)
        aRoute.closing = "The Steam lobby has a different owner. Ask the host for another invite.";
    else if (action == TunnelAction::Wait)
        aRoute.endpoint.account = account; // Signaling can beat the member list. Keep the original deadline.
    else if (action == TunnelAction::Reject)
        aRoute.closing = "Steam could not verify a unique lobby member.";
    else if (!aRoute.tunnel.Open(aHandle, account, m_localPort))
        aRoute.closing = "Could not open the local Steam tunnel.";
    else
    {
        aRoute.endpoint = {aRoute.tunnel.Port(), account};
        if (m_status.state == State::Connecting)
        {
            m_status.state = State::Connected;
            aEvents.opened = aRoute.endpoint;
        }
    }
}

void SteamRoom::Retire(Events& aEvents)
{
    for (auto it = m_routes.begin(); it != m_routes.end();)
    {
        auto& [handle, route] = *it++;
        if (route.closing.empty())
            continue;
        if (route.endpoint.port)
            aEvents.closed.push_back({route.endpoint.port, route.endpoint.account, route.closing});
        if (m_status.state != State::Hosting)
            return Fail(std::move(route.closing));
        Remove(handle);
    }
}

SteamRoom::Events SteamRoom::Update(uint64_t aNowMs)
{
    Events events;
    Retire(events);
    auto callbacks = m_steam.Poll();
    events.joinRequests = std::move(callbacks.JoinRequests);
    if (!m_launchRead && m_steam.IsReady())
    {
        const auto args = m_steam.GetLaunchArguments();
        const auto launch = ParseConnectLobby(args.Process, args.Apps);
        if (launch && std::ranges::find(events.joinRequests, launch) == events.joinRequests.end())
            events.joinRequests.push_back(launch);
        m_launchRead = true;
    }

    // Only a listener already published on the previous update can receive a connection.
    const bool hosting = m_status.state == State::Hosting;
    const bool sameUser = m_user && callbacks.User == m_user;
    for (const auto handle : callbacks.Incoming)
    {
        if (m_routes.contains(handle))
            continue;
        if (AcceptRoute(m_status.state, m_user, callbacks.User, m_routes.size(), kMaxPartyPlayers) &&
            m_steam.Accept(handle))
            m_routes.try_emplace(handle, m_steam, aNowMs);
        else
            m_steam.Close(handle);
    }
    for (const auto handle : callbacks.Connected)
        if (!m_routes.contains(handle))
            m_steam.Close(handle);

    if (!m_user)
        return events;
    if (!sameUser)
    {
        const auto reason = CloseMessage(SteamPort::CloseReason::AccountUnavailable, hosting);
        for (const auto& [handle, route] : m_routes)
            if (route.endpoint.port)
                events.closed.push_back({route.endpoint.port, route.endpoint.account, reason});
        Fail(reason);
        return events;
    }

    if (m_status.state == State::Creating || m_status.state == State::Joining)
    {
        LobbyResult(aNowMs);
        return events;
    }

    for (auto& [handle, route] : m_routes)
    {
        // Live routes depend only on the connection's cached, authenticated identity.
        if (route.endpoint.port && m_steam.GetConnectionInfo(handle).Peer == route.endpoint.account)
            continue;
        const auto closed =
            std::ranges::find_if(callbacks.Closed, [handle](const auto& aRow) { return aRow.first == handle; });
        if (closed != callbacks.Closed.end())
            route.closing = CloseMessage(closed->second, hosting);
        else if (route.endpoint.port)
            route.closing = CloseMessage(SteamPort::CloseReason::Unverified, hosting);
        else if (LobbyTimedOut(route.started, aNowMs))
            route.closing = "The Steam connection timed out. Check that the host is still playing.";
        else if (route.endpoint.account || std::ranges::find(callbacks.Connected, handle) != callbacks.Connected.end())
            Open(handle, route, events);
    }
    Retire(events);

    // Steam keeps the final messages until the next Poll. Give ENet one service pass with the
    // original port mapping before reporting that close, even if the sender already left the lobby.
    for (auto& [handle, route] : m_routes)
        if (route.endpoint.port)
            for (const auto& message : m_steam.Receive(handle))
                (void)route.tunnel.Forward(handle, message);
    for (const auto& [handle, reason] : callbacks.Closed)
        if (const auto it = m_routes.find(handle); it != m_routes.end())
            it->second.closing = CloseMessage(reason, hosting);
    return events;
}

void SteamRoom::Flush()
{
    for (auto& [handle, route] : m_routes)
        if (route.endpoint.port && route.closing.empty() && !route.tunnel.Poll())
            route.closing = "The Steam connection lost its authenticated account.";
}
} // namespace Coop
