#pragma once

#include <algorithm>

#include <copy/HandOver/Lease.h>
#include <core/Listen.h>
#include <NoCopyMove.h>
#include <Messages/MountMessages.h>

#include <glm/vec3.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class IActorBridge;
class IPlayerBridge;

struct World;
struct TransportService;
struct CharacterService;
struct MountEvent;
struct DismountEvent;
struct BoardEvent;

/**
 * @brief Riding: a player on a mount the host gives its game, a second player riding along, and getting off
 * (docs/design/player-mount.md).
 */
struct MountService
{
    MountService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, IActorBridge& aActorBridge,
                 IPlayerBridge& aPlayerBridge, CharacterService& aCharacters) noexcept;
    ~MountService() noexcept = default;

    NO_COPY_MOVE(MountService);

    // The mount our player rides, its ride asked or held (its session id), or 0.
    [[nodiscard]] uint32_t RiddenMount() const noexcept;
    // A copy's link onto a mount waits for our player's ride there (m_heldRides): getting on all the same, it collides with
    // nothing (MovementService), or it shoves the horse.
    [[nodiscard]] bool RideHeld(uint32_t aRiderId) const noexcept
    {
        return std::ranges::any_of(m_heldRides, [aRiderId](const auto& acHeld) { return acHeld.second == aRiderId; });
    }
    // Our player rides or rides along.
    [[nodiscard]] bool PlayerOnMount() const noexcept { return RiddenMount() || m_boardedMount; }
    // Ridden by a player (a session id): kept through cell loads, travels with the party.
    [[nodiscard]] bool IsPartyMount(uint32_t aSessionId) const noexcept;
    // A late joiner hears who rides what right after the spawns: a rider's or mount's copy was just made.
    void LinkPendingRides(uint32_t aSessionId) noexcept;
    // The frame's end: the Ride parts waiting for their copies' streams.
    void ApplyDueRides() noexcept;
    // The player's owned horse accompanies a tether move.
    void CarryMountTo(uint32_t aCellId, const glm::vec3& acPosition) noexcept;
    // The session ended: every mount this game kept is its own again, then nothing is remembered.
    void ReleaseAll() noexcept;
    void Clear() noexcept;

    void OnMountEvent(const MountEvent& acEvent) noexcept;
    void OnNotifyMount(const NotifyMount& acMessage) noexcept;
    // Our player got off the mount the host gave this game: the host takes it back.
    void OnDismountEvent(const DismountEvent& acEvent) noexcept;
    void OnNotifyMountRefused(const NotifyMountRefused& acMessage) noexcept;
    // Our player activated a horse a party player drives: on as a passenger, the host told.
    void OnBoardEvent(const BoardEvent& acEvent) noexcept;
    // Another player rides along: its copy seated at once (its replayed get-on never ends).
    void OnNotifyBoard(const NotifyBoard& acMessage) noexcept;
    // The ride ended: the mount is the host's again, a copy in its rider's game. A ride of ours the host ended itself
    // (its rider removed) is let go with nothing sent.
    void OnNotifyDismount(const NotifyDismount& acMessage) noexcept;
    void OnNotifyUnboard(const NotifyUnboard& acMessage) noexcept;

private:
    void KeepMount(uint32_t aFormId) noexcept;
    void ReleaseMount(uint32_t aFormId) noexcept;
    void LeaveBoard() noexcept;
    // Our rides the host refused or ended leave; our player off a refused one.
    void RunRides() noexcept;
    // A ride granted to our rider with no ask (a passenger handed the reins): ours to steer, or given back if off it.
    void AdoptRide(const NotifyMount& acMessage) noexcept;
    std::vector<uint32_t> ApplyRide(uint32_t aId, const std::string& acBytes) noexcept;
    // Our player off a ride the host refused or ended, once its get-on is over.
    // Our player's own ride on that mount still runs: a copy's link onto it waits (m_heldRides).
    [[nodiscard]] bool HoldsRideOn(uint32_t aMountId, uint32_t aMountFormId) const noexcept;
    void EndRefusedRide() noexcept;
    // Any rider's Detach empties its mount's one slot: the driver still on holds it again.
    void KeepDriverOn(const DismountEvent& acEvent) noexcept;

    World& m_world;
    TransportService& m_transport;
    IActorBridge& m_actorBridge;
    IPlayerBridge& m_playerBridge;
    CharacterService& m_characters;
    std::unordered_map<uint32_t, bool> m_mountPersistence; // form id -> persistence before this ride
    std::unordered_set<uint32_t> m_partyMounts; // session ids: ridden by a player, kept through cell loads
    std::unordered_map<uint32_t, uint32_t> m_pendingRides; // mount -> rider session ids, heard before both copies were made
    uint32_t m_boardedMount{};  // session id: our player rides along on it
    uint32_t m_boardingMount{}; // session id: asked the host for a seat on it
    bool m_refusedRide{};       // our player's ride the host refused or ended: off once its get-on is over
    bool m_pairEnded{};         // that ride's get-on pair ended by hand (PlayerEndsMountPair)
    // Each ride of a rider this game simulates (our player, the host's NPCs): its claim on the horse.
    struct Ride
    {
        Lease Claim;
        uint32_t MountId{};
    };
    std::unordered_map<uint32_t, Ride> m_rides; // by rider session id
    std::unordered_map<uint32_t, uint32_t> m_drivers; // mount -> its driver, session ids
    std::unordered_map<uint32_t, uint32_t> m_heldRides; // mount -> a copy driver held off it while our player is on it
    std::unordered_set<uint32_t> m_dueRides; // session ids: a Ride part waiting for its copy's stream

    std::vector<entt::scoped_connection> m_connections;
};
