#include <join/rules/Lobby.h>

namespace Coop
{
bool LobbyTimedOut(uint64_t aStartedMs, uint64_t aNowMs) noexcept
{
    return aNowMs >= aStartedMs && aNowMs - aStartedMs >= 30000;
}

bool ValidLobbyOwner(uint64_t aLocal, uint64_t aOwner, bool aHosting) noexcept
{
    return aLocal && aOwner && (aHosting == (aLocal == aOwner));
}

bool CanOpenTunnel(uint64_t aLocal, uint64_t aOwner, uint64_t aAccount, bool aMember, bool aDuplicate) noexcept
{
    return aLocal && aOwner && aAccount && aAccount != aLocal && aMember && !aDuplicate &&
           (aOwner == aLocal || aOwner == aAccount);
}
} // namespace Coop
