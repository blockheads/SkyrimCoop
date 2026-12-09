#pragma once

#include <copy/Holds/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <vector>

class IActorBridge;
struct ActionEvent;
struct DisconnectedEvent;
struct HoldEvent;
struct UpdateEvent;
struct World;

// A copy died by its own kill-move clip (DeathCalls::KillByClip): the one moment the holder's game reports its death.
struct CopyKilledByClipEvent
{
    uint32_t FormId{};
};

// A refused kill move's fallback, the engine's own (42350): a plain swing once the yielded clip has left.
class PlainSwings
{
public:
    static constexpr uint64_t cWaitMs = 2000; // a yielded clip that never leaves: no plain swing

    struct Swing
    {
        uint32_t AttackerId{};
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

    void Add(uint32_t aAttackerId, uint32_t aActionId, uint64_t aNow) { m_swings.push_back({aAttackerId, aActionId, aNow + cWaitMs}); }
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
    // The attacker's game, by what happens to a move.
    void OnAction(const ActionEvent& acAction) noexcept;        // its pair began: asks
    void OnHold(const HoldEvent& acEvent) noexcept;             // the host's answer, or the hold's end
    void OnClipKill(const CopyKilledByClipEvent& acEvent) noexcept; // its victim's copy died by its clip
    void OnUpdate(const UpdateEvent&) noexcept;                 // its attacker left its clip: over
    void Refused(const KillMove& acMove) noexcept;
    std::vector<KillMove>::iterator Forget(std::vector<KillMove>::iterator aMove) noexcept;
    [[nodiscard]] std::optional<OwnedActor> Own(uint32_t aSessionId) const noexcept;
    [[nodiscard]] std::optional<CopyActor> Copy(uint32_t aSessionId) const noexcept;
    // True once the swing is over: swung or given up.
    [[nodiscard]] bool RunSwing(const PlainSwings::Swing& acSwing) noexcept;

    void OnDisconnected(const DisconnectedEvent&) noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    std::vector<KillMove> m_moves;
    PlainSwings m_swings;
    std::vector<entt::scoped_connection> m_connections;
};
