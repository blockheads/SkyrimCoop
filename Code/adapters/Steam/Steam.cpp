#include <adapters/Steam/Steam.h>

#include <spdlog/spdlog.h>
#include <steam/isteamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>
#include <steam/steamclientpublic.h>
#include <windows.h>

#include <ProcAddress.h>
#include <algorithm>
#include <array>
#include <mutex>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Coop::Native
{
namespace
{
constexpr uint32_t kSkyrimAppId = 489830;
constexpr int kLobbyTypePrivate = 0; // ELobbyType, invitation required even for Steam friends.
constexpr int kFriendFlagImmediate = 0x04; // EFriendFlags

// Callback payloads (isteammatchmaking.h, isteamfriends.h; Windows packs them to 8).
#pragma pack(push, 8)
struct LobbyCreated
{
    int Result;
    uint64_t Lobby;
};
struct LobbyEnter
{
    uint64_t Lobby;
    uint32_t Permissions;
    bool Locked;
    uint32_t Response;
};
struct GameLobbyJoinRequested
{
    uint64_t Lobby;
    uint64_t Friend;
};
#pragma pack(pop)
static_assert(sizeof(LobbyCreated) == 16 && sizeof(LobbyEnter) == 24 && sizeof(GameLobbyJoinRequested) == 16);
constexpr int kLobbyCreatedId = 513, kLobbyEnterId = 504, kGameLobbyJoinRequestedId = 333;

// Steamworks' CCallbackBase (steam_api_internal.h): what SteamAPI_RegisterCallback dispatches to. Same declaration, so
// clang-cl lays out its vtable as the SDK's MSVC build does (no destructor slot).
class CallbackBase // NOLINT(cppcoreguidelines-virtual-class-destructor)
{
  public:
    virtual void Run(void* apParam) = 0;
    virtual void Run(void* apParam, bool aIoFailure, uint64_t aCall) = 0;
    virtual int GetCallbackSizeBytes() = 0;

  protected:
    uint8_t m_flags{};
    int m_callback{};
};

static_assert(sizeof(CallbackBase) == 16);

// SteamAPI_RunCallbacks dispatches to registered objects. Never give a socket a function pointer
// into this DLL, since a queued connection change can outlive a hot reload.
template <class T> class Inbox final : public CallbackBase
{
  public:
    explicit Inbox(int aId) noexcept
    {
        m_callback = aId;
    }
    void Run(void* apParam) override
    {
        if (apParam)
        {
            std::scoped_lock lock(m_lock);
            m_events.push_back(*static_cast<const T*>(apParam));
        }
    }
    void Run(void* apParam, bool aIoFailure, uint64_t) override
    {
        if (!aIoFailure)
            Run(apParam);
    }
    int GetCallbackSizeBytes() override
    {
        return static_cast<int>(sizeof(T));
    }
    [[nodiscard]] std::vector<T> Take()
    {
        std::scoped_lock lock(m_lock);
        return std::exchange(m_events, {});
    }

  private:
    std::mutex m_lock;
    std::vector<T> m_events;
};

struct Api
{
    // The flat API (steam_api_flat.h): each interface's functions take the interface as their first argument.
    HMODULE Module{};
    int (*GetHSteamUser)(){};
    void (*RegisterCallback)(CallbackBase*, int){};
    void (*UnregisterCallback)(CallbackBase*){};
    void* (*User)(){};
    bool (*LoggedOn)(void*){};
    uint64_t (*GetSteamId)(void*){};
    void* (*Friends)(){};
    const char* (*GetPersonaName)(void*){};
    int (*GetFriendCount)(void*, int){};
    uint64_t (*GetFriendByIndex)(void*, int, int){};
    const char* (*GetFriendPersonaName)(void*, uint64_t){};
    void (*ActivateGameOverlayInviteDialog)(void*, uint64_t){};
    void* (*Utils)(){};
    uint32_t (*GetAppId)(void*){};
    bool (*IsOverlayEnabled)(void*){};
    void* (*Apps)(){};
    int (*GetLaunchCommandLine)(void*, char*, int){};
    bool (*IsCallCompleted)(void*, uint64_t, bool*){};
    bool (*GetCallResult)(void*, uint64_t, void*, int, int, bool*){};
    void* (*Matchmaking)(){};
    uint64_t (*CreateLobby)(void*, int, int){};
    uint64_t (*JoinLobby)(void*, uint64_t){};
    void (*LeaveLobby)(void*, uint64_t){};
    bool (*InviteUserToLobby)(void*, uint64_t, uint64_t){};
    uint64_t (*GetLobbyOwner)(void*, uint64_t){};
    int (*GetNumLobbyMembers)(void*, uint64_t){};
    uint64_t (*GetLobbyMemberByIndex)(void*, uint64_t, int){};
    bool (*SetLobbyData)(void*, uint64_t, const char*, const char*){};
    const char* (*GetLobbyData)(void*, uint64_t, const char*){};
    void* (*Sockets)(){};
    HSteamListenSocket (*CreateListenSocketP2P)(void*, int, int, const SteamNetworkingConfigValue_t*){};
    HSteamNetConnection (*ConnectP2P)(void*, const SteamNetworkingIdentity*, int, int,
                                      const SteamNetworkingConfigValue_t*){};
    EResult (*AcceptConnection)(void*, HSteamNetConnection){};
    bool (*CloseConnection)(void*, HSteamNetConnection, int, const char*, bool){};
    bool (*CloseListenSocket)(void*, HSteamListenSocket){};
    EResult (*ConnectionStatus)(void*, HSteamNetConnection, SteamNetConnectionRealTimeStatus_t*, int,
                                SteamNetConnectionRealTimeLaneStatus_t*){};
    EResult (*SendMessage)(void*, HSteamNetConnection, const void*, uint32, int, int64*){};
    int (*ReceiveMessages)(void*, HSteamNetConnection, SteamNetworkingMessage_t**, int){};
    void (*RunCallbacks)(void*){};
    void (*ReleaseMessage)(SteamNetworkingMessage_t*){};
    void* (*NetworkingUtils)(){};
    void (*InitRelayNetworkAccess)(void*){};

    bool Loaded{};

    template <class T> bool Resolve(T& aFunction, const char* acName) noexcept
    {
        aFunction = ProcAddress<T>(Module, acName);
        return aFunction != nullptr;
    }

    bool Load() noexcept
    {
        if (Module)
            return Loaded;
        Module = GetModuleHandleW(L"steam_api64.dll");
        if (!Module)
            return false;
        Loaded = Resolve(GetHSteamUser, "SteamAPI_GetHSteamUser") &&
                 Resolve(RegisterCallback, "SteamAPI_RegisterCallback") &&
                 Resolve(UnregisterCallback, "SteamAPI_UnregisterCallback") &&
                 Resolve(User, "SteamAPI_SteamUser_v021") && Resolve(LoggedOn, "SteamAPI_ISteamUser_BLoggedOn") &&
                 Resolve(GetSteamId, "SteamAPI_ISteamUser_GetSteamID") &&
                 Resolve(Friends, "SteamAPI_SteamFriends_v017") &&
                 Resolve(GetPersonaName, "SteamAPI_ISteamFriends_GetPersonaName") &&
                 Resolve(Utils, "SteamAPI_SteamUtils_v010") && Resolve(GetAppId, "SteamAPI_ISteamUtils_GetAppID") &&
                 Resolve(IsCallCompleted, "SteamAPI_ISteamUtils_IsAPICallCompleted") &&
                 Resolve(GetCallResult, "SteamAPI_ISteamUtils_GetAPICallResult") &&
                 Resolve(Matchmaking, "SteamAPI_SteamMatchmaking_v009") &&
                 Resolve(CreateLobby, "SteamAPI_ISteamMatchmaking_CreateLobby") &&
                 Resolve(JoinLobby, "SteamAPI_ISteamMatchmaking_JoinLobby") &&
                 Resolve(LeaveLobby, "SteamAPI_ISteamMatchmaking_LeaveLobby") &&
                 Resolve(InviteUserToLobby, "SteamAPI_ISteamMatchmaking_InviteUserToLobby") &&
                 Resolve(GetLobbyOwner, "SteamAPI_ISteamMatchmaking_GetLobbyOwner") &&
                 Resolve(GetNumLobbyMembers, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers") &&
                 Resolve(GetLobbyMemberByIndex, "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex") &&
                 Resolve(SetLobbyData, "SteamAPI_ISteamMatchmaking_SetLobbyData") &&
                 Resolve(GetLobbyData, "SteamAPI_ISteamMatchmaking_GetLobbyData") &&
                 Resolve(Sockets, "SteamAPI_SteamNetworkingSockets_SteamAPI_v012") &&
                 Resolve(CreateListenSocketP2P, "SteamAPI_ISteamNetworkingSockets_CreateListenSocketP2P") &&
                 Resolve(ConnectP2P, "SteamAPI_ISteamNetworkingSockets_ConnectP2P") &&
                 Resolve(AcceptConnection, "SteamAPI_ISteamNetworkingSockets_AcceptConnection") &&
                 Resolve(CloseConnection, "SteamAPI_ISteamNetworkingSockets_CloseConnection") &&
                 Resolve(CloseListenSocket, "SteamAPI_ISteamNetworkingSockets_CloseListenSocket") &&
                 Resolve(SendMessage, "SteamAPI_ISteamNetworkingSockets_SendMessageToConnection") &&
                 Resolve(ReceiveMessages, "SteamAPI_ISteamNetworkingSockets_ReceiveMessagesOnConnection") &&
                 Resolve(RunCallbacks, "SteamAPI_ISteamNetworkingSockets_RunCallbacks") &&
                 Resolve(ReleaseMessage, "SteamAPI_SteamNetworkingMessage_t_Release") &&
                 Resolve(NetworkingUtils, "SteamAPI_SteamNetworkingUtils_SteamAPI_v004") &&
                 Resolve(InitRelayNetworkAccess, "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess");
        if (!Loaded)
            spdlog::error("Steam: steam_api64.dll lacks a required export");
        if (Loaded)
        {
            // Without queue telemetry, disable only the optional upload during play.
            if (!Resolve(ConnectionStatus, "SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus"))
                spdlog::warn("Steam send queue unavailable. Background saves disabled for Steam sessions.");
            // Optional: older wrappers can still join invites handed to a running game.
            Resolve(Apps, "SteamAPI_SteamApps_v008");
            Resolve(GetLaunchCommandLine, "SteamAPI_ISteamApps_GetLaunchCommandLine");

            // The directory and the overlay are independent of each other and of lobby transport.
            Resolve(GetFriendCount, "SteamAPI_ISteamFriends_GetFriendCount");
            Resolve(GetFriendByIndex, "SteamAPI_ISteamFriends_GetFriendByIndex");
            Resolve(GetFriendPersonaName, "SteamAPI_ISteamFriends_GetFriendPersonaName");
            Resolve(IsOverlayEnabled, "SteamAPI_ISteamUtils_IsOverlayEnabled");
            Resolve(ActivateGameOverlayInviteDialog, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog");
        }
        return Loaded;
    }
};

bool Account(uint64_t aId) noexcept
{
    const CSteamID id(aId);
    return id.IsValid() && id.BIndividualAccount();
}

bool LobbyId(uint64_t aId) noexcept
{
    const CSteamID id(aId);
    return id.IsValid() && id.IsLobby() && id.GetAccountID() != 0;
}

std::array<SteamNetworkingConfigValue_t, 4> ConnectionOptions() noexcept
{
    std::array<SteamNetworkingConfigValue_t, 4> options{};
    options[0].SetInt32(k_ESteamNetworkingConfig_SendRateMin, SteamPort::kSendRate);
    options[1].SetInt32(k_ESteamNetworkingConfig_SendRateMax, SteamPort::kSendRate);
    options[2].SetInt32(k_ESteamNetworkingConfig_SendBufferSize, SteamPort::kSendBuffer);
    options[3].SetInt32(k_ESteamNetworkingConfig_TimeoutConnected, SteamPort::kSilenceMs);
    return options;
}
} // namespace

struct Steam::Impl
{
    using Status = SteamNetConnectionStatusChangedCallback_t;
    struct Request
    {
        uint64_t call{};
        SteamId target{}; // Zero for CreateLobby.
    };
    struct Socket
    {
        SteamId expected{};
        HSteamListenSocket listener{};
        ConnectionInfo info;
        bool accepted{};
        bool closed{};
        bool invalid{};
    };

    Api api;
    Inbox<GameLobbyJoinRequested> invites{kGameLobbyJoinRequestedId};
    Inbox<Status> changes{Status::k_iCallback};
    bool registered{};
    SteamId user{};
    void* matchmaking{};
    void* utils{};
    void* sockets{};
    Request request;
    std::vector<Request> abandoned;
    SteamId lobby{};
    HSteamListenSocket listener{k_HSteamListenSocket_Invalid};
    std::unordered_map<Connection, Socket> connections;

    bool RefreshSockets() noexcept
    {
        sockets = nullptr;
        if (!api.Load() || !api.GetHSteamUser())
            return false;
        void* pUser = api.User();
        utils = api.Utils();
        if (!pUser || !utils || api.GetAppId(utils) != kSkyrimAppId)
            return false;
        const auto id = api.GetSteamId(pUser);
        if (!Account(id) || (user && user != id))
            return false;
        // An existing P2P connection can survive loss of matchmaking. Still require the same local account.
        matchmaking = api.LoggedOn(pUser) ? api.Matchmaking() : nullptr;
        sockets = api.Sockets();
        if (!sockets || (!registered && !matchmaking))
            return false;
        if (!registered)
        {
            void* pNetworking = api.NetworkingUtils();
            if (!pNetworking)
                return false;
            api.RegisterCallback(&invites, kGameLobbyJoinRequestedId);
            api.RegisterCallback(&changes, Status::k_iCallback);
            registered = true;
            user = id;
            api.InitRelayNetworkAccess(pNetworking);
        }
        return true;
    }

    [[nodiscard]] LobbyResult Result(Request aRequest) const noexcept
    {
        bool failed = false;
        if (!api.IsCallCompleted(utils, aRequest.call, &failed))
            return {};
        constexpr LobbyResult failure{.Done = true, .Reason = LobbyError::Failed};
        if (failed)
            return failure;
        if (!aRequest.target)
        {
            LobbyCreated created{};
            if (!api.GetCallResult(utils, aRequest.call, &created, sizeof(created), kLobbyCreatedId, &failed) || failed)
                return failure;
            if (created.Result != k_EResultOK || !LobbyId(created.Lobby))
                return failure;
            return {.Done = true, .Lobby = created.Lobby};
        }
        LobbyEnter entered{};
        if (!api.GetCallResult(utils, aRequest.call, &entered, sizeof(entered), kLobbyEnterId, &failed) || failed)
            return failure;
        switch (entered.Response)
        {
        case k_EChatRoomEnterResponseDoesntExist:
            return {.Done = true, .Reason = LobbyError::Missing};
        case k_EChatRoomEnterResponseFull:
            return {.Done = true, .Reason = LobbyError::Full};
        case k_EChatRoomEnterResponseNotAllowed:
            return {.Done = true, .Reason = LobbyError::Denied};
        case k_EChatRoomEnterResponseSuccess:
            if (entered.Lobby == aRequest.target)
                return {.Done = true, .Lobby = entered.Lobby};
            break;
        default:
            break;
        }
        return failure;
    }

    // Steam cannot cancel an outstanding create/join. Leave a late success without disturbing a retry.
    void Reap() noexcept
    {
        std::erase_if(abandoned, [&](Request aRequest) {
            if (aRequest.target && aRequest.target == request.target)
                return false;
            const auto result = Result(aRequest);
            if (result.Lobby && result.Lobby != lobby)
                api.LeaveLobby(matchmaking, result.Lobby);
            return result.Done;
        });
    }

    void StatusChanged(const Status& aChange, Events& aEvents) noexcept
    {
        const auto handle = aChange.m_hConn;
        const auto& info = aChange.m_info;
        if (handle == k_HSteamNetConnection_Invalid)
            return;
        if (info.m_eState == k_ESteamNetworkingConnectionState_Connecting && listener &&
            info.m_hListenSocket == listener)
        {
            // The global callback also reports connections belonging to the game or other plugins.
            if (connections
                    .try_emplace(handle, Socket{.expected = info.m_identityRemote.GetSteamID64(), .listener = listener})
                    .second)
                aEvents.Incoming.push_back(handle);
            return;
        }

        const auto it = connections.find(handle);
        if (it == connections.end() || it->second.closed || info.m_hListenSocket != it->second.listener)
            return;
        auto& socket = it->second;
        if (info.m_eState == k_ESteamNetworkingConnectionState_Connected)
        {
            const auto id = info.m_identityRemote.GetSteamID64();
            if (!socket.accepted || !Account(id) || (socket.expected && id != socket.expected) ||
                (socket.info.Peer && id != socket.info.Peer) ||
                (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Unauthenticated) != 0)
            {
                aEvents.Closed.emplace_back(handle, CloseReason::Unverified);
                api.CloseConnection(sockets, handle, 0, nullptr, false);
                connections.erase(it);
                return;
            }
            if (!socket.info.Peer)
            {
                socket.info = {id, (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Relayed) != 0};
                aEvents.Connected.push_back(handle);
            }
        }
        else if (info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer ||
                 info.m_eState == k_ESteamNetworkingConnectionState_ProblemDetectedLocally)
        {
            // CloseConnection discards unread messages. The owner drains this handle after Poll.
            socket.closed = true;
            const std::string_view debug(info.m_szEndDebug, sizeof(info.m_szEndDebug));
            spdlog::debug("Steam socket closed ({}) {}", info.m_eEndReason, debug.substr(0, debug.find('\0')));
            const bool otherClosed = info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer;
            aEvents.Closed.emplace_back(handle, otherClosed ? CloseReason::ClosedByOther : CloseReason::Lost);
        }
    }

    void ReleaseClosed(Events& aEvents) noexcept
    {
        std::erase_if(connections, [&](const auto& aRow) {
            if (aRow.second.invalid && !aRow.second.closed)
            {
                aEvents.Closed.emplace_back(aRow.first, CloseReason::Lost);
                return true;
            }
            if (!aRow.second.closed)
                return false;
            api.CloseConnection(sockets, aRow.first, 0, nullptr, false);
            return true;
        });
    }

    void CloseSockets() noexcept
    {
        if (void* pSockets = api.GetHSteamUser() ? api.Sockets() : nullptr)
        {
            for (const auto& [handle, socket] : connections)
                api.CloseConnection(pSockets, handle, 0, nullptr, false);
            if (listener)
                api.CloseListenSocket(pSockets, listener);
        }
        connections.clear();
        listener = k_HSteamListenSocket_Invalid;
        sockets = nullptr;
    }
};

Steam::Steam() noexcept : m_pImpl(std::make_unique<Impl>())
{
}

Steam::~Steam()
{
    auto& impl = *m_pImpl;
    if (!impl.registered || GetModuleHandleW(L"steam_api64.dll") != impl.api.Module)
        return;
    impl.api.UnregisterCallback(&impl.changes);
    impl.api.UnregisterCallback(&impl.invites);
    impl.CloseSockets();
    if (!impl.api.GetHSteamUser())
        return;
    impl.matchmaking = impl.api.Matchmaking();
    if (impl.matchmaking)
    {
        impl.utils = impl.api.Utils();
        if (impl.utils)
        {
            if (impl.request.call)
                impl.abandoned.push_back(std::exchange(impl.request, {}));
            impl.Reap();
        }
        if (impl.lobby)
            impl.api.LeaveLobby(impl.matchmaking, impl.lobby);
    }
}

bool Steam::IsReady() noexcept
{
    return m_pImpl->RefreshSockets() && m_pImpl->matchmaking;
}

SteamPort::SteamId Steam::GetUserId() noexcept
{
    return IsReady() ? m_pImpl->user : 0;
}

std::string Steam::GetPersonaName() noexcept
{
    const auto& api = m_pImpl->api;
    void* pFriends = IsReady() ? api.Friends() : nullptr;
    const char* pName = pFriends ? api.GetPersonaName(pFriends) : nullptr;
    return pName ? pName : "";
}

std::optional<SteamPort::FriendList> Steam::GetFriends() noexcept
{
    const auto& api = m_pImpl->api;
    if (!IsReady() || !api.GetFriendCount || !api.GetFriendByIndex || !api.GetFriendPersonaName)
        return std::nullopt;
    void* pFriends = api.Friends();
    if (!pFriends)
        return std::nullopt;
    const int count = api.GetFriendCount(pFriends, kFriendFlagImmediate);
    if (count < 0)
        return std::nullopt;

    FriendList friends;
    for (int i = 0; i < count; ++i)
    {
        const auto id = api.GetFriendByIndex(pFriends, i, kFriendFlagImmediate);
        if (!Account(id) || id == m_pImpl->user)
            continue;
        const char* pName = api.GetFriendPersonaName(pFriends, id);
        if (pName && *pName && std::string_view(pName) != "[unknown]")
            friends.emplace(id, pName);
    }
    return friends;
}

SteamPort::LaunchArguments Steam::GetLaunchArguments() noexcept
{
    LaunchArguments result;
    if (const wchar_t* pLine = GetCommandLineW())
        for (const auto ch : std::wstring_view(pLine))
            result.Process += ch < 0x80 ? static_cast<char>(ch) : '?';

    const auto& api = m_pImpl->api;
    if (IsReady() && api.Apps && api.GetLaunchCommandLine)
        if (void* pApps = api.Apps())
        {
            std::array<char, 4096> line{};
            const int size = api.GetLaunchCommandLine(pApps, line.data(), static_cast<int>(line.size()));
            line.back() = '\0';
            if (size > 0 && size < static_cast<int>(line.size()) - 1)
                result.Apps = line.data();
        }
    return result;
}

SteamPort::Events Steam::Poll() noexcept
{
    auto& impl = *m_pImpl;
    Events events;
    if (!impl.RefreshSockets())
    {
        if (impl.listener || !impl.connections.empty())
        {
            for (const auto& [handle, socket] : impl.connections)
                if (!socket.closed)
                    events.Closed.emplace_back(handle, CloseReason::AccountUnavailable);
            impl.CloseSockets();
        }
        return events;
    }
    events.User = impl.user;
    impl.ReleaseClosed(events);
    if (impl.matchmaking)
        impl.Reap();
    impl.api.RunCallbacks(impl.sockets);
    for (const auto& invite : impl.invites.Take())
        if (LobbyId(invite.Lobby))
            events.JoinRequests.push_back(invite.Lobby);
    for (const auto& change : impl.changes.Take())
        impl.StatusChanged(change, events);
    return events;
}

bool Steam::CreatePrivateLobby(int aMaxMembers) noexcept
{
    auto& impl = *m_pImpl;
    if (aMaxMembers <= 0 || impl.request.call || impl.lobby || !IsReady())
        return false;
    impl.request = {impl.api.CreateLobby(impl.matchmaking, kLobbyTypePrivate, aMaxMembers), 0};
    return impl.request.call != 0;
}

bool Steam::JoinLobby(SteamId aLobby) noexcept
{
    auto& impl = *m_pImpl;
    if (!LobbyId(aLobby) || impl.request.call || impl.lobby || !IsReady())
        return false;
    const auto call = impl.api.JoinLobby(impl.matchmaking, aLobby);
    if (!call)
        return false;
    impl.request = {call, aLobby};
    return true;
}

SteamPort::LobbyResult Steam::PollLobbyRequest() noexcept
{
    auto& impl = *m_pImpl;
    if (!impl.request.call)
        return {};
    if (!IsReady())
    {
        impl.abandoned.push_back(std::exchange(impl.request, {}));
        return {.Done = true, .Reason = LobbyError::Failed};
    }
    const auto result = impl.Result(impl.request);
    if (result.Done)
    {
        impl.request = {};
        impl.lobby = result.Lobby;
    }
    return result;
}

SteamPort::SteamId Steam::GetLobbyOwner(SteamId aLobby) noexcept
{
    const auto& impl = *m_pImpl;
    if (!aLobby || aLobby != impl.lobby || !IsReady())
        return 0;
    const auto owner = impl.api.GetLobbyOwner(impl.matchmaking, aLobby);
    return Account(owner) ? owner : 0;
}

bool Steam::IsLobbyMember(SteamId aLobby, SteamId aUser) noexcept
{
    const auto& impl = *m_pImpl;
    if (!aLobby || aLobby != impl.lobby || !Account(aUser) || !IsReady())
        return false;
    const int count = impl.api.GetNumLobbyMembers(impl.matchmaking, aLobby);
    for (int i = 0; i < count; ++i)
        if (impl.api.GetLobbyMemberByIndex(impl.matchmaking, aLobby, i) == aUser)
            return true;
    return false;
}

bool Steam::SetLobbyData(SteamId aLobby, const std::string& acKey, const std::string& acValue) noexcept
{
    const auto& impl = *m_pImpl;
    return aLobby && aLobby == impl.lobby && IsReady() &&
           impl.api.SetLobbyData(impl.matchmaking, aLobby, acKey.c_str(), acValue.c_str());
}

std::string Steam::GetLobbyData(SteamId aLobby, const std::string& acKey) noexcept
{
    const auto& impl = *m_pImpl;
    if (!aLobby || aLobby != impl.lobby || !IsReady())
        return {};
    const char* pValue = impl.api.GetLobbyData(impl.matchmaking, aLobby, acKey.c_str());
    return pValue ? pValue : "";
}

bool Steam::InviteToLobby(SteamId aLobby, SteamId aFriend) noexcept
{
    const auto& impl = *m_pImpl;
    return aLobby && aLobby == impl.lobby && Account(aFriend) && IsReady() &&
           impl.api.InviteUserToLobby(impl.matchmaking, aLobby, aFriend);
}

bool Steam::OpenInviteOverlay(SteamId aLobby) noexcept
{
    const auto& impl = *m_pImpl;
    const auto& api = impl.api;
    const auto owner = GetLobbyOwner(aLobby);
    if (!owner || owner != impl.user || !api.ActivateGameOverlayInviteDialog || !api.IsOverlayEnabled ||
        !api.IsOverlayEnabled(impl.utils))
        return false;
    void* pFriends = api.Friends();
    if (!pFriends)
        return false;
    api.ActivateGameOverlayInviteDialog(pFriends, aLobby);
    return true;
}

void Steam::LeaveLobby(SteamId aLobby) noexcept
{
    auto& impl = *m_pImpl;
    if (impl.request.call && (!aLobby || aLobby == impl.request.target))
        impl.abandoned.push_back(std::exchange(impl.request, {}));
    if (aLobby && aLobby == impl.lobby)
    {
        if (impl.api.GetHSteamUser())
            if (void* pMatchmaking = impl.api.Matchmaking())
                impl.api.LeaveLobby(pMatchmaking, aLobby);
        impl.lobby = 0;
    }
}

bool Steam::Listen() noexcept
{
    auto& impl = *m_pImpl;
    if (!IsReady())
        return false;
    if (impl.listener)
        return true;
    const auto options = ConnectionOptions();
    impl.listener = impl.api.CreateListenSocketP2P(impl.sockets, 0, static_cast<int>(options.size()), options.data());
    return impl.listener != k_HSteamListenSocket_Invalid;
}

void Steam::StopListening() noexcept
{
    auto& impl = *m_pImpl;
    if (!impl.listener)
        return;
    const auto listener = std::exchange(impl.listener, k_HSteamListenSocket_Invalid);
    // CloseListenSocket also frees incoming connections that have not reached our inbox.
    if (impl.api.GetHSteamUser())
        if (void* pSockets = impl.api.Sockets())
            impl.api.CloseListenSocket(pSockets, listener);
    std::erase_if(impl.connections, [listener](const auto& aRow) { return aRow.second.listener == listener; });
}

SteamPort::Connection Steam::Connect(SteamId aPeer) noexcept
{
    if (!Account(aPeer) || !IsReady())
        return 0;
    auto& impl = *m_pImpl;
    SteamNetworkingIdentity target{};
    target.SetSteamID64(aPeer);
    const auto options = ConnectionOptions();
    const auto handle = impl.api.ConnectP2P(impl.sockets, &target, 0, static_cast<int>(options.size()), options.data());
    if (handle != k_HSteamNetConnection_Invalid)
        impl.connections.emplace(handle, Impl::Socket{.expected = aPeer, .accepted = true});
    return handle;
}

bool Steam::Accept(Connection aConnection) noexcept
{
    auto& impl = *m_pImpl;
    const auto it = impl.connections.find(aConnection);
    if (it == impl.connections.end() || !impl.listener || it->second.listener != impl.listener || it->second.closed ||
        it->second.accepted || !IsReady())
        return false;
    if (impl.api.AcceptConnection(impl.sockets, aConnection) != k_EResultOK)
    {
        Close(aConnection);
        return false;
    }
    it->second.accepted = true;
    return true;
}

SteamPort::ConnectionInfo Steam::GetConnectionInfo(Connection aConnection) noexcept
{
    const auto& impl = *m_pImpl;
    const auto it = impl.connections.find(aConnection);
    // Only StatusChanged authenticates an account. Receive checks the sender of each
    // message against it, including the last batch from a closed connection.
    if (it == impl.connections.end() || it->second.invalid)
        return {};
    return it->second.info;
}

SteamPort::ConnectionStatus Steam::GetConnectionStatus(Connection aConnection) noexcept
{
    const auto& impl = *m_pImpl;
    if (!impl.sockets || !impl.api.ConnectionStatus)
        return {};
    SteamNetConnectionRealTimeStatus_t status{};
    if (impl.api.ConnectionStatus(impl.sockets, aConnection, &status, 0, nullptr) != k_EResultOK)
        return {};
    // ENet owns reliability. Its datagrams are themselves sent as unreliable Steam messages.
    ConnectionStatus result{status.m_cbPendingReliable == 0 && status.m_cbPendingUnreliable == 0};
    if (status.m_eState == k_ESteamNetworkingConnectionState_Connected && status.m_nPing >= 0)
        result.pingMs = status.m_nPing;
    return result;
}

bool Steam::Send(Connection aConnection, const void* apData, size_t aSize, bool aReliable) noexcept
{
    const auto& impl = *m_pImpl;
    const auto it = impl.connections.find(aConnection);
    if (it == impl.connections.end() || !it->second.info.Peer || it->second.closed || it->second.invalid || !apData ||
        !aSize || aSize > k_cbMaxSteamNetworkingSocketsMessageSizeSend || !impl.sockets)
        return false;
    const int flags = aReliable ? k_nSteamNetworkingSend_Reliable : k_nSteamNetworkingSend_UnreliableNoNagle;
    return impl.api.SendMessage(impl.sockets, aConnection, apData, static_cast<uint32>(aSize), flags, nullptr) ==
           k_EResultOK;
}

std::vector<std::vector<uint8_t>> Steam::Receive(Connection aConnection) noexcept
{
    auto& impl = *m_pImpl;
    std::vector<std::vector<uint8_t>> messages;
    const auto it = impl.connections.find(aConnection);
    if (it == impl.connections.end() || !it->second.info.Peer || it->second.invalid || !impl.sockets)
        return messages;

    std::array<SteamNetworkingMessage_t*, 64> batch{};
    // Bound a live sender's work per poll. A closed connection has a finite final queue.
    for (int i = 0; i < 4 || it->second.closed; ++i)
    {
        const int count =
            impl.api.ReceiveMessages(impl.sockets, aConnection, batch.data(), static_cast<int>(batch.size()));
        if (count < 0)
            it->second.invalid = true;
        if (count <= 0)
            break;
        for (auto* pMessage : std::span(batch).first(static_cast<size_t>(count)))
        {
            if (!pMessage)
                continue;
            if (pMessage->m_conn == aConnection && pMessage->m_identityPeer.GetSteamID64() == it->second.info.Peer &&
                pMessage->m_pData && pMessage->m_cbSize > 0 &&
                pMessage->m_cbSize <= k_cbMaxSteamNetworkingSocketsMessageSizeSend)
            {
                const std::span bytes(static_cast<const uint8_t*>(pMessage->m_pData),
                                      static_cast<size_t>(pMessage->m_cbSize));
                messages.emplace_back(bytes.begin(), bytes.end());
            }
            impl.api.ReleaseMessage(pMessage);
        }
        if (count < static_cast<int>(batch.size()))
            break;
    }
    return messages;
}

void Steam::Close(Connection aConnection) noexcept
{
    auto& impl = *m_pImpl;
    if (impl.connections.erase(aConnection) && impl.api.GetHSteamUser())
        if (void* pSockets = impl.api.Sockets())
            impl.api.CloseConnection(pSockets, aConnection, 0, "SkyrimCoop: closed", true);
}
} // namespace Coop::Native
