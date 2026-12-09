#pragma once

#include <copy/Holds/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <vector>

class IActorBridge;
struct ActionEvent;
struct ActorLeftKillMoveEvent;
struct DisconnectedEvent;
struct HoldEvent;
struct World;

// A copy died by its own kill-move clip (DeathCalls::KillByClip): the one moment the holder's game reports its death.
struct CopyKilledByClipEvent
{
    uint32_t FormId{};
};

// A kill move this game's actor began on another game's actor, for as long as it runs.
struct KillMove
{
    Hold Held; // its attacker and its victim locked, neither taken: each game plays its own half
    uint32_t AttackerId{};
    uint32_t VictimId{};
    uint32_t ActionId{};
};

// Kill moves between games (docs/re/systems/kill-moves.md). The attacker's game asks for the pair's hold as the pair
// begins and decides the death: its copy of the victim dies by its own clip, and that death is the victim's on every
// game (ActorKillRequest, which the host passes on from a holder alone), its fall this game's physics'.
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    struct PendingSwing
    {
        uint32_t AttackerId{};
        uint32_t ActionId{};
    };

    // The attacker's game, by what happens to a move.
    void OnAction(const ActionEvent& acAction) noexcept;                // its pair began: asks
    void OnHold(const HoldEvent& acEvent) noexcept;                     // the host's answer, or the hold's end
    void OnClipKill(const CopyKilledByClipEvent& acEvent) noexcept;     // its victim's copy died by its clip
    void OnLeftKillMove(const ActorLeftKillMoveEvent& acEvent) noexcept; // its attacker left its clip: over, or plain swing
    void Refused(const KillMove& acMove) noexcept;
    std::vector<KillMove>::iterator Forget(std::vector<KillMove>::iterator aMove) noexcept;
    [[nodiscard]] std::optional<OwnedActor> Own(uint32_t aSessionId) const noexcept;
    [[nodiscard]] std::optional<CopyActor> Copy(uint32_t aSessionId) const noexcept;

    void OnDisconnected(const DisconnectedEvent&) noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    std::vector<KillMove> m_moves;
    std::vector<PendingSwing> m_swings;
    std::vector<entt::scoped_connection> m_connections;
};
