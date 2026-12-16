#pragma once

#include <NoCopyMove.h>
#include <deque>
#include <join/SteamPort.h>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace Coop::Tests
{
class FakeSteam;

// One hub per fixture, constructed before its games. Handles are never reused across reconnects.
class SteamHub
{
  public:
    SteamHub() = default;
    ~SteamHub() = default;
    NO_COPY_MOVE(SteamHub);

  private:
    friend class FakeSteam;
    using SteamId = SteamPort::SteamId;
    struct Lobby
    {
        SteamId owner{};
        size_t capacity{};
        std::set<SteamId> members;
        std::map<std::string, std::string> data;
    };
    std::map<SteamId, FakeSteam*> users;
    std::map<SteamId, Lobby> lobbies;
    SteamId nextLobby{109775241234567890ULL};
    SteamPort::Connection nextConnection{1};
};

class FakeSteam final : public SteamPort
{
  public:
    FakeSteam(SteamHub& aHub, SteamId aAccount, std::string aName = {});
    ~FakeSteam() override;
    NO_COPY_MOVE(FakeSteam);

    LaunchArguments launch;
    bool signedOut{};
    std::optional<FriendList> friends{std::in_place}; // Independent of which games are running.
    bool overlayEnabled{true};
    std::vector<SteamId> inviteDialogs;
    std::vector<std::pair<SteamId, SteamId>> invites; // lobby and sender
    SteamId delayedMember{};                          // Missing from this game's view of the lobby.
    std::optional<SteamId> reportedPeer;              // Force a stale connection observation.
    size_t admissionReads{};
    size_t dropNextUnreliableAtLeast{}; // Bytes. Zero disables loss.
    void ChooseJoin(SteamId aLobby);
    void Drop(Connection aConnection);

    [[nodiscard]] bool IsReady() noexcept override;
    [[nodiscard]] SteamId GetUserId() noexcept override;
    [[nodiscard]] std::string GetPersonaName() noexcept override;
    [[nodiscard]] std::optional<FriendList> GetFriends() noexcept override;
    [[nodiscard]] LaunchArguments GetLaunchArguments() noexcept override;
    [[nodiscard]] Events Poll() noexcept override;

    [[nodiscard]] bool CreatePrivateLobby(int aMaxMembers) noexcept override;
    [[nodiscard]] bool JoinLobby(SteamId aLobby) noexcept override;
    [[nodiscard]] LobbyResult PollLobbyRequest() noexcept override;
    [[nodiscard]] SteamId GetLobbyOwner(SteamId aLobby) noexcept override;
    [[nodiscard]] bool IsLobbyMember(SteamId aLobby, SteamId aUser) noexcept override;
    [[nodiscard]] bool SetLobbyData(SteamId aLobby, const std::string& acKey,
                                    const std::string& acValue) noexcept override;
    [[nodiscard]] std::string GetLobbyData(SteamId aLobby, const std::string& acKey) noexcept override;
    [[nodiscard]] bool InviteToLobby(SteamId aLobby, SteamId aFriend) noexcept override;
    [[nodiscard]] bool OpenInviteOverlay(SteamId aLobby) noexcept override;
    void LeaveLobby(SteamId aLobby) noexcept override;

    [[nodiscard]] bool Listen() noexcept override;
    void StopListening() noexcept override;
    [[nodiscard]] Connection Connect(SteamId aPeer) noexcept override;
    [[nodiscard]] bool Accept(Connection aConnection) noexcept override;
    [[nodiscard]] ConnectionInfo GetConnectionInfo(Connection aConnection) noexcept override;
    SteamId congested{};
    std::map<SteamId, int> pings;
    [[nodiscard]] ConnectionStatus GetConnectionStatus(Connection aConnection) noexcept override
    {
        const auto account = GetConnectionInfo(aConnection).Peer;
        ConnectionStatus status{account != congested};
        if (const auto it = pings.find(account); it != pings.end())
            status.pingMs = it->second;
        return status;
    }
    [[nodiscard]] bool Send(Connection aConnection, const void* apData, size_t aSize, bool aReliable) noexcept override;
    [[nodiscard]] std::vector<std::vector<uint8_t>> Receive(Connection aConnection) noexcept override;
    void Close(Connection aConnection) noexcept override;

  private:
    struct Link
    {
        SteamId account{};
        Connection other{};
        bool incoming{};
        bool accepted{};
        bool connected{};
        bool closing{};
        bool reported{};
        std::deque<std::vector<uint8_t>> inbox;
    };
    struct Request
    {
        SteamId lobby{};
        int capacity{};
        bool waited{};
    };

    [[nodiscard]] FakeSteam* Find(SteamId aAccount) const;
    [[nodiscard]] SteamHub::Lobby* Current(SteamId aLobby) const;
    void End(Connection aConnection, CloseReason aReason);

    SteamHub& m_hub;
    SteamId m_user{};
    std::string m_name;
    SteamId m_lobby{};
    std::optional<Request> m_request;
    bool m_listening{};
    std::map<Connection, Link> m_links;
    Events m_pending;
};
} // namespace Coop::Tests
