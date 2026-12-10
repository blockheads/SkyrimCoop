#pragma once

#include <network/ENetInterface.h>

#include <Messages/PhysicsMessages.h>
#include <physics/BodyAuthority.h>
#include <physics/BodyMotions.h>
#include <physics/BodyStream.h>
#include <physics/PairedPoses.h>

#include <map>
#include <NoCopyMove.h>

struct HostLocks;
struct HostRouter;
struct HostCharacters;
struct HostBodiesGame;
struct HostNetwork;
struct HostPlayers;

/**
 * @brief The host arbitrates every body (docs/design/physics-authority-plan.md, piece 2): one row a body, its claim
 * (BodyAuthority) and last state, streamed to the games that do not simulate it (BodyStream).
 */
struct HostBodies
{
    using ConnectionId_t = Net::ConnectionId_t;

    HostBodies(HostRouter& aRouter, HostNetwork& aNetwork, const HostPlayers& acPlayers, const HostCharacters& acCharacters,
               const HostLocks& acLocks, const HostBodiesGame& acGame) noexcept;

    ~HostBodies() noexcept = default;
    NO_COPY_MOVE(HostBodies);

    void Update(uint64_t aTick) noexcept;
    void OnPlayerLeft(ConnectionId_t aPlayer) noexcept;
    // A guest's actor ragdoll came to rest (RecordKind::kRagdoll): stop refreshing its stale moving frames.
    void OnRagdollRested(uint32_t aActorId, uint64_t aTick) noexcept;
    // An actor left the session: discard per-actor ragdoll claim history.
    void OnActorRemoved(uint32_t aActorId) noexcept;
    // The host's game placed that reference itself: nobody's again, where it was put.
    void OnHostPlaced(const GameId& acObject, const glm::vec3& acWhere) noexcept;
    // Closer than this to its last state, the host's body was put there by that state, not by the host's game.
    static constexpr float kPlacedApart = 16.f;
    // An authority is silent after BodyTolerances::kSilentMs and this many updates without a state.
    static constexpr uint32_t kQuietUpdates = 30;

private:
    struct Row
    {
        BodyFrame Frame{};
        uint64_t Tick{};      // its state's time (the frame clock)
        uint64_t Heard{};     // when its authority last spoke
        uint32_t Quiet{};     // updates since then: one long frame (a stall) is not silence
        bool FromGuest{};     // a guest's rest the host's game is still putting
        bool Given{};         // FromGuest: the host's game was sent it
        bool Placed{};        // where the host's game put it, not where its physics settled it
        bool HostMoved{};     // a guest's corpse, last moved by the host's player
        uint64_t Released{};  // a guest's corpse made nobody's then (its owner is told before the row goes)
    };

    void OnStates(const BodyStatesRequest& acMessage, ConnectionId_t aSender) noexcept;
    // The host's player's touches and grabs, and what its bodies touch.
    void TakeHands(uint64_t aTick, const std::vector<BodyKey>& acHeld) noexcept;
    // The host's game's reads of the bodies it simulates.
    void Read(uint64_t aTick) noexcept;
    void Stream(uint64_t aTick) noexcept;
    // Nobody's again: the host's game simulates it from where it is.
    void Unclaim(const BodyKey& acKey, const char* acpWhy) noexcept;
    // Drop a ragdoll row and its global claim while remembering each prior sender's floor to refuse delayed frames.
    void RetireRow(const BodyKey& acKey, bool aRested, ConnectionId_t aSettler = 0) noexcept;
    // A ragdoll body the sender's character owns, or any corpse (a player may drag it).
    [[nodiscard]] bool MayClaim(const BodyKey& acKey, ConnectionId_t aSender) const noexcept;
    [[nodiscard]] bool IsGuest(uint32_t aPlayer) const noexcept;
    // A guest's character's ragdoll body (shown here as its copy's).
    [[nodiscard]] bool IsCopy(const BodyKey& acKey) const noexcept;
    // A connection's number in BodyAuthority (its claims), and back; 0 is nobody.
    [[nodiscard]] uint32_t NumberOf(ConnectionId_t aPlayer) noexcept;

    struct RagdollRest
    {
        ConnectionId_t Owner{};
        uint64_t Tick{};
    };

    struct AcceptedClaim
    {
        BodyAuthority::Claim Claim{};
        uint64_t Tick{};
        bool Rested{};
        bool Superseded{};
    };

    HostNetwork& m_network;
    const HostPlayers& m_players;
    const HostCharacters& m_characters;
    const HostLocks& m_locks;
    const HostBodiesGame& m_game;
    BodyAuthority m_authority;
    std::map<BodyKey, Row> m_rows;
    std::map<ConnectionId_t, BodyStream> m_streams;
    BodyMotions m_motions;
    PairedPoses m_paired; // what Havok pairs with its player's bodies, and where each lay
    std::vector<BodyKey> m_held; // the host's player holds them
    std::map<ConnectionId_t, uint32_t> m_numbers;
    std::map<uint32_t, RagdollRest> m_ragdollRested;
    std::map<std::pair<BodyKey, ConnectionId_t>, AcceptedClaim> m_accepted;
    std::map<std::pair<BodyKey, ConnectionId_t>, AcceptedClaim> m_retired;
    uint32_t m_lastNumber{};
    uint64_t m_tick{};
};
