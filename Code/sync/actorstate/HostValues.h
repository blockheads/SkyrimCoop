#pragma once

#include <network/ENetInterface.h>
#include <Messages/ActorStateMessages.h>

#include <NoCopyMove.h>

struct HostLocks;
struct HostCharacters;
struct HostRouter;

// Actor values: a hit lands in its owner's game, which then reports the resulting values to the others. A player's
// character's values also go into its record for its later spawns.
struct HostValues
{
    using ConnectionId_t = Net::ConnectionId_t;

    // Registers its rules with aRouter.
    HostValues(HostRouter& aRouter, HostCharacters& aCharacters, const HostLocks& acLocks) noexcept;

    ~HostValues() noexcept = default;
    NO_COPY_MOVE(HostValues);

private:
    // The relayed requests, watched: into the record, which a read of the host's copy never overwrites
    // (docs/design/death.md, "Copies").
    void OnValues(const ActorValueChangesRequest& acRequest, ConnectionId_t aSender) noexcept;
    void OnMaxValues(const ActorMaxValueChangesRequest& acRequest, ConnectionId_t aSender) noexcept;
    void OnActorKill(const ActorKillRequest& acRequest, ConnectionId_t aSender) const noexcept;

    const HostRouter& m_router;
    HostCharacters& m_characters;
    const HostLocks& m_locks;
};
