#pragma once

#include <copy/HandOver/Lease.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <vector>

class IActorBridge;
struct ActionEvent;
struct DisconnectedEvent;
struct UpdateEvent;
struct World;

// A kill move this game's actor starts on an actor it does not own, as a lease (ClaimService::Borrow;
// docs/re/systems/kill-moves.md): its NPC victim taken (its death kept for the give-back) or its player victim locked.
// Refused, the pair ends here; done, letting the lease go gives its members back.
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    void OnAction(const ActionEvent& acAction) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    // A kill move one of this game's actors began on another game's actor.
    struct Move
    {
        Lease Claim;
        uint32_t ActorId{}; // the attacker's session id: its form id is its own only while they still match
        uint32_t ActorFormId{};
        uint32_t VictimFormId{};
        uint32_t ActionId{};
        bool Npc{}; // its victim to take
    };
    // A refused kill move's plain swing, once the yielded clip has left.
    struct Swing
    {
        uint32_t ActorId{};
        uint32_t FormId{};
        uint32_t ActionId{};
        uint64_t Until{};
    };
    // The attacker, if that form is still the actor the move began with and this game's.
    [[nodiscard]] std::optional<OwnedActor> Attacker(uint32_t aSessionId, uint32_t aFormId) const noexcept;
    // True once the move is over here: its lease is let go.
    [[nodiscard]] bool Run(Move& aMove) noexcept;
    void EndPair(const Move& acMove) noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    std::vector<Move> m_moves;
    std::vector<Swing> m_swings;
    std::vector<entt::scoped_connection> m_connections;
};
