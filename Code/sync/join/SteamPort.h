#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Coop
{
// Identity queries may refresh the Steam API. They cannot join, leave or consume events.
struct SteamDirectory
{
    using SteamId = uint64_t;
    using FriendList = std::map<SteamId, std::string>;

    virtual ~SteamDirectory() = default;
    [[nodiscard]] virtual SteamId GetUserId() noexcept = 0;
    [[nodiscard]] virtual std::string GetPersonaName() noexcept = 0;
    // Read on demand. An unavailable directory is different from an empty one.
    [[nodiscard]] virtual std::optional<FriendList> GetFriends() noexcept = 0;
};

// One game thread owns the port. Poll transfers copies of Steam's callback data to that thread.
struct SteamPort : SteamDirectory
{
    using Connection = uint32_t;
    // Drain a full ENet window inside a frame, before ENet starts retransmitting.
    static constexpr int32_t kSendRate = 4 * 1024 * 1024;
    static constexpr int32_t kSendBuffer = 2 * 1024 * 1024;
    // Steam's own limit for a connected peer's silence (10 s by default), as enet's Net::kSilenceMs (Tunnel.cpp).
    static constexpr int32_t kSilenceMs = 30'000;

    struct LaunchArguments
    {
        std::string Process;
        std::string Apps;
    };
    enum class LobbyError : uint8_t
    {
        None,
        Missing,
        Full,
        Denied,
        Failed
    };
    enum class CloseReason : uint8_t
    {
        ClosedByOther,
        Lost,
        Unverified,
        AccountUnavailable
    };
    struct LobbyResult
    {
        bool Done{};
        SteamId Lobby{};
        LobbyError Reason{};
    };
    struct Events
    {
        SteamId User{}; // Local account owning the sockets for this poll, zero if unavailable.
        std::vector<SteamId> JoinRequests;
        std::vector<Connection> Incoming;
        std::vector<Connection> Connected;
        // Receive the last messages before the next Poll releases these handles.
        std::vector<std::pair<Connection, CloseReason>> Closed;
    };
    struct ConnectionInfo
    {
        SteamId Peer{}; // Authenticated Steam account, zero until Connected.
        bool Relayed{};
    };

    struct ConnectionStatus
    {
        bool queueEmpty{};
        std::optional<int> pingMs;
    };

    [[nodiscard]] virtual bool IsReady() noexcept = 0;
    [[nodiscard]] virtual LaunchArguments GetLaunchArguments() noexcept = 0;
    [[nodiscard]] virtual Events Poll() noexcept = 0;

    // One outstanding create or join. LeaveLobby(0) abandons a pending request.
    [[nodiscard]] virtual bool CreatePrivateLobby(int aMaxMembers) noexcept = 0;
    [[nodiscard]] virtual bool JoinLobby(SteamId aLobby) noexcept = 0;
    [[nodiscard]] virtual LobbyResult PollLobbyRequest() noexcept = 0;
    [[nodiscard]] virtual SteamId GetLobbyOwner(SteamId aLobby) noexcept = 0;
    // P2P accepts connection attempts from any user of the app. Check membership before admission.
    [[nodiscard]] virtual bool IsLobbyMember(SteamId aLobby, SteamId aUser) noexcept = 0;
    [[nodiscard]] virtual bool SetLobbyData(SteamId aLobby, const std::string& acKey,
                                            const std::string& acValue) noexcept = 0;
    [[nodiscard]] virtual std::string GetLobbyData(SteamId aLobby, const std::string& acKey) noexcept = 0;
    [[nodiscard]] virtual bool InviteToLobby(SteamId aLobby, SteamId aFriend) noexcept = 0;
    // For the current owner. True means the dialog was requested, with no delivery receipt.
    [[nodiscard]] virtual bool OpenInviteOverlay(SteamId aLobby) noexcept = 0;
    virtual void LeaveLobby(SteamId aLobby) noexcept = 0;

    [[nodiscard]] virtual bool Listen() noexcept = 0;
    virtual void StopListening() noexcept = 0;
    [[nodiscard]] virtual Connection Connect(SteamId aPeer) noexcept = 0;
    [[nodiscard]] virtual bool Accept(Connection aConnection) noexcept = 0;
    [[nodiscard]] virtual ConnectionInfo GetConnectionInfo(Connection aConnection) noexcept = 0;
    [[nodiscard]] virtual ConnectionStatus GetConnectionStatus(Connection aConnection) noexcept = 0;
    [[nodiscard]] virtual bool Send(Connection aConnection, const void* apData, size_t aSize,
                                    bool aReliable) noexcept = 0;
    [[nodiscard]] virtual std::vector<std::vector<uint8_t>> Receive(Connection aConnection) noexcept = 0;
    virtual void Close(Connection aConnection) noexcept = 0;
};
} // namespace Coop
