#include <fake/FakeSteam.h>

#include <algorithm>
#include <span>
#include <utility>

namespace Coop::Tests
{
FakeSteam::FakeSteam(SteamHub& aHub, SteamId aAccount, std::string aName) : m_hub(aHub), m_name(std::move(aName))
{
    if (aAccount && m_hub.users.emplace(aAccount, this).second)
        m_user = aAccount;
}

FakeSteam::~FakeSteam()
{
    while (!m_links.empty())
        Close(m_links.begin()->first);
    LeaveLobby(m_lobby);
    m_hub.users.erase(m_user);
}

FakeSteam* FakeSteam::Find(SteamId aAccount) const
{
    const auto it = m_hub.users.find(aAccount);
    return it == m_hub.users.end() ? nullptr : it->second;
}

bool FakeSteam::IsReady() noexcept
{
    return !signedOut && m_user != 0;
}

SteamPort::SteamId FakeSteam::GetUserId() noexcept
{
    ++admissionReads;
    return IsReady() ? m_user : 0;
}

std::string FakeSteam::GetPersonaName() noexcept
{
    return IsReady() ? m_name : std::string{};
}

std::optional<SteamPort::FriendList> FakeSteam::GetFriends() noexcept
{
    return IsReady() ? friends : std::nullopt;
}

SteamPort::LaunchArguments FakeSteam::GetLaunchArguments() noexcept
{
    return launch;
}

void FakeSteam::ChooseJoin(SteamId aLobby)
{
    if (aLobby && IsReady())
        m_pending.JoinRequests.push_back(aLobby);
}

SteamPort::Events FakeSteam::Poll() noexcept
{
    m_pending.User = IsReady() ? m_user : 0;
    std::erase_if(m_links, [](const auto& aRow) { return aRow.second.reported; });
    for (const auto handle : m_pending.Connected)
        m_links.at(handle).connected = true;
    for (const auto& [handle, reason] : m_pending.Closed)
        m_links.at(handle).reported = true;
    return std::exchange(m_pending, {});
}

bool FakeSteam::CreatePrivateLobby(int aMaxMembers) noexcept
{
    if (!IsReady() || aMaxMembers <= 0 || m_request || m_lobby)
        return false;
    m_request = Request{.capacity = aMaxMembers};
    return true;
}

bool FakeSteam::JoinLobby(SteamId aLobby) noexcept
{
    if (!IsReady() || !aLobby || m_request || m_lobby)
        return false;
    m_request = Request{.lobby = aLobby};
    return true;
}

SteamPort::LobbyResult FakeSteam::PollLobbyRequest() noexcept
{
    if (!m_request || !std::exchange(m_request->waited, true))
        return {};
    const auto request = *m_request;
    m_request.reset();
    if (request.capacity)
    {
        m_lobby = m_hub.nextLobby++;
        m_hub.lobbies.emplace(m_lobby, SteamHub::Lobby{m_user, static_cast<size_t>(request.capacity), {m_user}, {}});
    }
    else
    {
        const auto it = m_hub.lobbies.find(request.lobby);
        if (it == m_hub.lobbies.end())
            return {.Done = true, .Reason = LobbyError::Missing};
        if (std::ranges::none_of(invites, [&](const auto& aInvite) { return aInvite.first == request.lobby; }))
            return {.Done = true, .Reason = LobbyError::Denied};
        auto& lobby = it->second;
        if (lobby.members.size() >= lobby.capacity)
            return {.Done = true, .Reason = LobbyError::Full};
        lobby.members.insert(m_user);
        m_lobby = request.lobby;
    }
    return {.Done = true, .Lobby = m_lobby};
}

SteamHub::Lobby* FakeSteam::Current(SteamId aLobby) const
{
    if (!aLobby || aLobby != m_lobby)
        return nullptr;
    return &m_hub.lobbies.at(aLobby);
}

SteamPort::SteamId FakeSteam::GetLobbyOwner(SteamId aLobby) noexcept
{
    ++admissionReads;
    const auto* pLobby = Current(aLobby);
    return pLobby ? pLobby->owner : 0;
}

bool FakeSteam::IsLobbyMember(SteamId aLobby, SteamId aUser) noexcept
{
    ++admissionReads;
    const auto* pLobby = Current(aLobby);
    return pLobby && aUser != delayedMember && pLobby->members.contains(aUser);
}

bool FakeSteam::SetLobbyData(SteamId aLobby, const std::string& acKey, const std::string& acValue) noexcept
{
    auto* pLobby = Current(aLobby);
    if (!pLobby || pLobby->owner != m_user)
        return false;
    pLobby->data[acKey] = acValue;
    return true;
}

std::string FakeSteam::GetLobbyData(SteamId aLobby, const std::string& acKey) noexcept
{
    const auto* pLobby = Current(aLobby);
    return pLobby && pLobby->data.contains(acKey) ? pLobby->data.at(acKey) : std::string{};
}

bool FakeSteam::InviteToLobby(SteamId aLobby, SteamId aFriend) noexcept
{
    auto* pFriend = Find(aFriend);
    if (!Current(aLobby) || !pFriend || pFriend == this)
        return false;
    pFriend->invites.emplace_back(aLobby, m_user);
    return true;
}

bool FakeSteam::OpenInviteOverlay(SteamId aLobby) noexcept
{
    if (!IsReady() || GetLobbyOwner(aLobby) != m_user || !overlayEnabled)
        return false;
    inviteDialogs.push_back(aLobby);
    return true;
}

void FakeSteam::LeaveLobby(SteamId aLobby) noexcept
{
    if (m_request && (!aLobby || aLobby == m_request->lobby))
        m_request.reset();
    if (auto* pLobby = Current(aLobby))
    {
        pLobby->members.erase(m_user);
        if (pLobby->members.empty())
            m_hub.lobbies.erase(aLobby);
        else if (pLobby->owner == m_user)
            pLobby->owner = *pLobby->members.begin();
        m_lobby = 0;
    }
}

bool FakeSteam::Listen() noexcept
{
    m_listening = IsReady();
    return m_listening;
}

void FakeSteam::StopListening() noexcept
{
    m_listening = false;
    for (auto it = m_links.begin(); it != m_links.end();)
    {
        const auto current = it++;
        if (current->second.incoming)
            Close(current->first);
    }
}

SteamPort::Connection FakeSteam::Connect(SteamId aPeer) noexcept
{
    if (!IsReady() || !aPeer || aPeer == m_user)
        return 0;
    const auto handle = m_hub.nextConnection++;
    auto& link = m_links[handle];
    link.account = aPeer;
    auto* pTarget = Find(aPeer);
    if (!pTarget || !pTarget->m_listening)
        End(handle, CloseReason::Lost);
    else
    {
        link.other = m_hub.nextConnection++;
        pTarget->m_links.emplace(link.other, Link{.account = m_user, .other = handle, .incoming = true});
        pTarget->m_pending.Incoming.push_back(link.other);
    }
    return handle;
}

bool FakeSteam::Accept(Connection aConnection) noexcept
{
    const auto it = m_links.find(aConnection);
    if (it == m_links.end() || !it->second.incoming || it->second.closing || it->second.accepted ||
        std::ranges::find(m_pending.Incoming, aConnection) != m_pending.Incoming.end())
        return false;
    auto& link = it->second;
    auto* pCaller = Find(link.account);
    link.accepted = true;
    pCaller->m_links.at(link.other).accepted = true;
    m_pending.Connected.push_back(aConnection);
    pCaller->m_pending.Connected.push_back(link.other);
    return true;
}

SteamPort::ConnectionInfo FakeSteam::GetConnectionInfo(Connection aConnection) noexcept
{
    const auto it = m_links.find(aConnection);
    if (it == m_links.end() || !it->second.connected)
        return {};
    return {reportedPeer.value_or(it->second.account), true};
}

bool FakeSteam::Send(Connection aConnection, const void* apData, size_t aSize, bool aReliable) noexcept
{
    const auto it = m_links.find(aConnection);
    if (it == m_links.end() || !it->second.connected || it->second.closing || !apData || !aSize ||
        aSize > size_t{512} * 1024)
        return false;
    if (!aReliable && dropNextUnreliableAtLeast && aSize >= dropNextUnreliableAtLeast)
    {
        dropNextUnreliableAtLeast = 0;
        return true;
    }
    const auto& link = it->second;
    auto& far = Find(link.account)->m_links.at(link.other);
    const std::span bytes(static_cast<const uint8_t*>(apData), aSize);
    far.inbox.emplace_back(bytes.begin(), bytes.end());
    return true;
}

std::vector<std::vector<uint8_t>> FakeSteam::Receive(Connection aConnection) noexcept
{
    std::vector<std::vector<uint8_t>> messages;
    const auto it = m_links.find(aConnection);
    if (it == m_links.end() || !it->second.connected)
        return messages;
    auto& link = it->second;
    while (!link.inbox.empty() && (messages.size() < 256 || link.reported))
    {
        messages.push_back(std::move(link.inbox.front()));
        link.inbox.pop_front();
    }
    return messages;
}

void FakeSteam::End(Connection aConnection, CloseReason aReason)
{
    auto& link = m_links.at(aConnection);
    if (std::exchange(link.closing, true))
        return;
    m_pending.Closed.emplace_back(aConnection, aReason);
}

void FakeSteam::Drop(Connection aConnection)
{
    const auto it = m_links.find(aConnection);
    if (it == m_links.end() || it->second.closing)
        return;
    End(aConnection, CloseReason::Lost);
    Find(it->second.account)->End(it->second.other, CloseReason::Lost);
}

void FakeSteam::Close(Connection aConnection) noexcept
{
    const auto link = m_links.extract(aConnection);
    if (!link)
        return;
    if (!link.mapped().closing)
        Find(link.mapped().account)->End(link.mapped().other, CloseReason::ClosedByOther);
    std::erase(m_pending.Incoming, aConnection);
    std::erase(m_pending.Connected, aConnection);
    std::erase_if(m_pending.Closed, [aConnection](const auto& aRow) { return aRow.first == aConnection; });
}
} // namespace Coop::Tests
