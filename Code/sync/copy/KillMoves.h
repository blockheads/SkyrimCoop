#pragma once

#include <copy/Holds/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <vector>

class IActorBridge;
struct ActionEvent;
struct ActorDeathChangeEvent;
struct DisconnectedEvent;
struct HoldEvent;
struct NotifyActorKill;
struct UpdateEvent;
struct World;

// This game's actor that began a kill move, by session id: its form id is its own only while the two still match.
struct KillMoveAttacker
{
    uint32_t SessionId{};
    uint32_t FormId{};
};

// A refused kill move's fallback, the engine's own (42350): a plain swing once the yielded clip has left.
class PlainSwings
{
public:
    static constexpr uint64_t cWaitMs = 2000; // a yielded clip that never leaves: no plain swing

    struct Swing
    {
        KillMoveAttacker By;
        uint32_t ActionId{};
        uint64_t Until{};
    };
    enum class Step : uint8_t
    {
        kWait,
        kSwing, // a swing the engine refuses waits too
        kGiveUp,
    };
    // A waiting swing this frame: given up past its wait or with its attacker gone; else it swings once its attacker
    // is out of the yielded pair (aBusy: still in a pair or kill move).
    [[nodiscard]] static constexpr Step Next(const Swing& acSwing, uint64_t aNow, bool aAttackerHere, bool aBusy) noexcept
    {
        if (aNow > acSwing.Until || !aAttackerHere)
            return Step::kGiveUp;
        return aBusy ? Step::kWait : Step::kSwing;
    }

    void Add(const KillMoveAttacker& acBy, uint32_t aActionId, uint64_t aNow) { m_swings.push_back({acBy, aActionId, aNow + cWaitMs}); }
    // acOver(swing): true once it swung or gave up.
    template <class TOver> void Run(const TOver& acOver) { std::erase_if(m_swings, acOver); }
    void Clear() noexcept { m_swings.clear(); }

private:
    std::vector<Swing> m_swings;
};

// A kill move this game's actor began on another game's actor, for as long as it runs.
struct KillMove
{
    Hold Held; // its attacker and its victim locked, neither taken: each game plays its own half
    KillMoveAttacker Attacker;
    uint32_t VictimId{};
    uint32_t VictimFormId{};
    uint32_t ActionId{};
    bool Reported = false; // OnDeath acts once per move (dying then dead)
};

// Kill moves between games (docs/re/systems/kill-moves.md). The attacker's game asks for the pair's hold as the pair
// begins and decides the death: its copy of the victim dies by its own clip, and that death is the victim's on every
// game (ActorKillRequest, which the host passes on from a holder alone), its fall this game's physics'. The victim's
// game obeys: its actor dies at that word.
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    // The attacker's game, by what happens to a move.
    void OnAction(const ActionEvent& acAction) noexcept;        // its pair began: asks
    void OnHold(const HoldEvent& acEvent) noexcept;             // the host's answer, or the hold's end
    void OnDeath(const ActorDeathChangeEvent& acEvent) noexcept; // its victim's copy died by its clip
    void OnUpdate(const UpdateEvent&) noexcept;                 // its attacker left its clip: over
    void Refused(const KillMove& acMove) noexcept;
    // The attacker, if that form is still the actor the move began with and this game's.
    [[nodiscard]] std::optional<OwnedActor> Find(const KillMoveAttacker& acAttacker) const noexcept;
    // True once the swing is over: swung or given up.
    [[nodiscard]] bool RunSwing(const PlainSwings::Swing& acSwing) noexcept;

    // The victim's game.
    void OnActorKill(const NotifyActorKill& acMessage) noexcept;

    void OnDisconnected(const DisconnectedEvent&) noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    std::vector<KillMove> m_moves;
    PlainSwings m_swings;
    std::vector<entt::scoped_connection> m_connections;
};
