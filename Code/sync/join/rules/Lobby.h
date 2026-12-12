#pragma once
#include <cstdint>
#include <string_view>

namespace Coop
{
// Version 1 required a Steam control handshake. Version 2 carries only ENet datagrams.
inline constexpr std::string_view kLobbyProtocol = "2";

[[nodiscard]] bool LobbyTimedOut(uint64_t aStartedMs, uint64_t aNowMs) noexcept;
[[nodiscard]] bool ValidLobbyOwner(uint64_t aLocal, uint64_t aOwner, bool aHosting) noexcept;
[[nodiscard]] bool CanOpenTunnel(uint64_t aLocal, uint64_t aOwner, uint64_t aAccount, bool aMember,
                                 bool aDuplicate) noexcept;
} // namespace Coop
