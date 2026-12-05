#pragma once

#include <Messages/RelayedMessages.h>
#include <NoCopyMove.h>
#include <network/ENetInterface.h>
#include <Messages/WorldState.h>

#include <cstdint>
#include <deque>

struct ActivateRequest;
struct ContainerChangeRequest;
struct ConsoleCommandRequest;
struct HostCharacters;
struct HostWorldGame;
struct HostPlayers;
struct HostRouter;
struct LockChangeRequest;
struct ObjectStateRequest;

// A guest's doors, levers, locks, containers and destructibles: proposals the host's world takes. The host's own go out as its
// object changes (HostWorldState).
struct HostObjects
{
    using ConnectionId_t = Net::ConnectionId_t;

    // Registers its rules with aRouter.
    HostObjects(HostRouter& aRouter, const HostPlayers& acPlayers, const HostCharacters& acCharacters, const HostWorldGame& acGame) noexcept;
    NO_COPY_MOVE(HostObjects);

    // A guest's container change the host's open item menu kept waiting: tried again, for kRetryTicks at most.
    void Update(uint64_t aTick) noexcept;

  private:
    static constexpr uint64_t kRetryTicks = 3000; // ms
    // The host's game runs a guest's activation with its copy; the others get what changed as its rows.
    void OnActivate(const ActivateRequest& acRequest, ConnectionId_t aSender) const noexcept;
    // A guest's player picked a lock, or used a key.
    void OnLockChange(const LockChangeRequest& acRequest, ConnectionId_t aSender) const noexcept;
    // A guest's player took or stored an item.
    void OnContainerChange(const ContainerChangeRequest& acRequest, ConnectionId_t aSender) noexcept;
    // A guest's state row: only a destructible's health, taken as damage (DestructionRow::GuestDamages).
    void OnObjectState(const ObjectStateRequest& acRequest, ConnectionId_t aSender) const noexcept;
    // A guest's world-mutating console command, executed on the host against the resolved target.
    void OnConsoleCommand(const ConsoleCommandRequest& acRequest, ConnectionId_t aSender) const noexcept;

    const HostPlayers& m_players;
    const HostCharacters& m_characters;
    const HostWorldGame& m_game;
    std::deque<std::pair<ObjectChange, uint64_t>> m_waiting; // the change, its first tick (0 until an Update)
};
