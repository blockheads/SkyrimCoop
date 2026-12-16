#pragma once
#include <Values/GameVersions.h>
#include <cstdint>
#include <join/RoomTypes.h>
#include <string>
#include <string_view>

namespace Coop
{
// Compare the actual wire version before opening a route.
inline std::string LobbyProtocol()
{
    return std::to_string(kProtocol);
}

[[nodiscard]] bool LobbyTimedOut(uint64_t aStartedMs, uint64_t aNowMs) noexcept;
[[nodiscard]] bool ValidLobbyOwner(uint64_t aLocal, uint64_t aOwner, bool aHosting) noexcept;
[[nodiscard]] bool CanOpenTunnel(uint64_t aLocal, uint64_t aOwner, uint64_t aAccount, bool aMember,
                                 bool aDuplicate) noexcept;
[[nodiscard]] bool MayInvite(RoomState aState, uint64_t aLocal, uint64_t aFriend, uint64_t aOwner);
enum class TunnelAction : uint8_t { Open, OwnerChanged, Wait, Reject };
[[nodiscard]] TunnelAction PlanTunnel(uint64_t aLocal, uint64_t aPrevious, uint64_t aOwner, uint64_t aAccount,
                                      bool aMember, bool aDuplicate);
[[nodiscard]] bool AcceptRoute(RoomState aState, uint64_t aLocal, uint64_t aUser, size_t aRoutes, uint32_t aPartyLimit);
} // namespace Coop
