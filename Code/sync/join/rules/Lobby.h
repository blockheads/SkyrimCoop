#pragma once
#include <Values/GameVersions.h>
#include <cstdint>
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
} // namespace Coop
