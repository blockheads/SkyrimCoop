#include <plugin/Play/SteamRoom.h>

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
    if (!m_steam.CreateLobby(kMaxPartyPlayers))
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
    return m_status.state == State::Hosting && aSteamFriend && aSteamFriend != m_user &&
           m_steam.GetLobbyOwner(m_status.lobby) == m_user && m_steam.InviteToLobby(m_status.lobby, aSteamFriend);
}

uint64_t SteamRoom::Account(uint16_t aPeerPort) const
{
    if (aPeerPort)
        for (const auto& [handle, route] : m_routes)
            if (route.tunnel.Port() == aPeerPort)
                return route.endpoint.account;
    return 0;
}

void SteamRoom::Disconnect(uint16_t aPeerPort)
{
    if (!aPeerPort)
        return;
    for (const auto& [handle, route] : m_routes)
        if (route.endpoint.port == aPeerPort)
        {
            if (m_status.state == State::Hosting)
                Remove(handle);
            else
                Stop();
            return;
        }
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
        if (!host && result.Reason == 4)
            return Fail("The Steam lobby is full.");
        if (!host && result.Reason == 2)
            return Fail("The Steam lobby no longer exists. Ask the host for another invite.");
        return Fail("Steam lobby request failed (result " + std::to_string(result.Reason) + ").");
    }
    const auto requested = std::exchange(m_status.lobby, result.Lobby);
    if (!host && requested != result.Lobby)
        return Fail("Steam returned a different lobby.");
    m_status.owner = m_steam.GetLobbyOwner(result.Lobby);
    if (!ValidLobbyOwner(m_user, m_status.owner, host) || !m_steam.IsLobbyMember(result.Lobby, m_user))
        return Fail("Steam could not verify the lobby owner and membership.");
    if (host)
    {
        if (!m_steam.SetLobbyData(result.Lobby, kProtocolKey, std::string(kLobbyProtocol)) || !m_steam.Listen())
            return Fail("Steam could not publish the lobby protocol or listen for friends.");
        m_status.state = State::Hosting;
        return;
    }

    if (m_steam.GetLobbyData(result.Lobby, kProtocolKey) != kLobbyProtocol)
        return Fail("The lobby does not use SkyrimCoop protocol " + std::string(kLobbyProtocol) +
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
    const bool duplicate =
        std::ranges::any_of(m_routes, [account](const auto& aRow) { return aRow.second.endpoint.account == account; });
    if (!CanOpenTunnel(m_user, m_status.owner, account, m_steam.IsLobbyMember(m_status.lobby, account), duplicate))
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
    const bool online = m_user && m_steam.GetUserId() == m_user;
    const bool ownerChanged = m_status.owner && m_steam.GetLobbyOwner(m_status.lobby) != m_status.owner;
    for (const auto handle : callbacks.Incoming)
    {
        if (m_routes.contains(handle))
            continue;
        if (hosting && online && !ownerChanged && m_routes.size() < kMaxPartyPlayers - 1 && m_steam.Accept(handle))
            m_routes.try_emplace(handle, m_steam, aNowMs);
        else
            m_steam.Close(handle);
    }
    for (const auto handle : callbacks.Connected)
        if (!m_routes.contains(handle))
            m_steam.Close(handle);

    if (!m_user)
        return events;
    if (!online || (hosting && ownerChanged))
    {
        const std::string reason = online ? "Steam changed the lobby owner." : "The Steam account is unavailable.";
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
        const auto closed =
            std::ranges::find_if(callbacks.Closed, [handle](const auto& aRow) { return aRow.first == handle; });
        if (closed != callbacks.Closed.end())
        {
            if (!route.endpoint.port)
                route.closing = closed->second.empty() ? "Steam closed the connection to the host." : closed->second;
            continue;
        }
        if (ownerChanged)
            route.closing = "The original host left the Steam lobby.";
        else if (route.endpoint.port)
        {
            if (!m_steam.IsLobbyMember(m_status.lobby, route.endpoint.account))
                route.closing = "The Steam account left the lobby.";
        }
        else if (LobbyTimedOut(route.started, aNowMs))
            route.closing = "The Steam connection timed out. Check that the host is still playing.";
        else if (std::ranges::find(callbacks.Connected, handle) != callbacks.Connected.end())
            Open(handle, route, events);
    }
    Retire(events);

    // Steam keeps the final messages until the next Poll. Give ENet one service pass with the
    // original port mapping before reporting that close, even if the sender already left the lobby.
    for (auto& [handle, route] : m_routes)
        if (route.endpoint.port)
            for (const auto& message : m_steam.Receive(handle))
                (void)route.tunnel.Forward(handle, message);
    for (auto& [handle, reason] : callbacks.Closed)
        if (const auto it = m_routes.find(handle); it != m_routes.end())
            it->second.closing = reason.empty() ? "Steam connection closed." : std::move(reason);
    return events;
}

void SteamRoom::Flush()
{
    for (auto& [handle, route] : m_routes)
        if (route.endpoint.port && route.closing.empty() && !route.tunnel.Poll())
            route.closing = "The Steam connection lost its authenticated account.";
}
} // namespace Coop
