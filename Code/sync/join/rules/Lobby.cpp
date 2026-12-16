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

bool MayInvite(RoomState aState, uint64_t aLocal, uint64_t aFriend, uint64_t aOwner)
{
    return aState == RoomState::Hosting && aFriend && aFriend != aLocal && aOwner == aLocal;
}

TunnelAction PlanTunnel(uint64_t aLocal, uint64_t aPrevious, uint64_t aOwner, uint64_t aAccount,
                        bool aMember, bool aDuplicate)
{
    if (aOwner && aOwner != aPrevious)
        return TunnelAction::OwnerChanged;
    // Signaling can beat the member list. Preserve the original deadline.
    if (!aMember && !aDuplicate)
        return TunnelAction::Wait;
    return CanOpenTunnel(aLocal, aOwner, aAccount, aMember, aDuplicate) ? TunnelAction::Open : TunnelAction::Reject;
}

bool AcceptRoute(RoomState aState, uint64_t aLocal, uint64_t aUser, size_t aRoutes, uint32_t aPartyLimit)
{
    return aState == RoomState::Hosting && aLocal && aUser == aLocal && aPartyLimit && aRoutes < aPartyLimit - 1;
}
} // namespace Coop
