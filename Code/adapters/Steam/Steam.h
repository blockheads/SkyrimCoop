#pragma once

#include <NoCopyMove.h>
#include <join/SteamPort.h>
#include <memory>
#include <optional>

namespace Coop::Native
{
// One per game. Destroy on the thread pumping Steam callbacks before unloading the plugin.
class Steam final : public SteamPort
{
  public:
    Steam() noexcept;
    ~Steam() override;
    NO_COPY_MOVE(Steam);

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
    [[nodiscard]] ConnectionStatus GetConnectionStatus(Connection aConnection) noexcept override;
    [[nodiscard]] bool Send(Connection aConnection, const void* apData, size_t aSize, bool aReliable) noexcept override;
    [[nodiscard]] std::vector<std::vector<uint8_t>> Receive(Connection aConnection) noexcept override;
    void Close(Connection aConnection) noexcept override;

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};
} // namespace Coop::Native
