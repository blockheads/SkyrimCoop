#pragma once

#include <copy/HandOver/Lease.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <vector>

class IActorBridge;
struct ActionEvent;
struct DisconnectedEvent;
struct NotifyClaimedKill;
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

// A kill move this game's actor starts on an actor it does not own, as a lease (ClaimService::Borrow;
// docs/re/systems/kill-moves.md). Refused, the pair ends here; done, letting the lease go gives its members back.
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    void OnAction(const ActionEvent& acAction) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    // This game's actor died in its kill move on the claim holder's game: it dies here by that word.
    void OnClaimedKill(const NotifyClaimedKill& acMessage) noexcept;

    // A kill move one of this game's actors began on another game's actor.
    struct Move
    {
        Lease Claim;
        KillMoveAttacker Attacker;
        uint32_t VictimId{};
        uint32_t VictimFormId{};
        uint32_t ActionId{};
        bool Granted{};       // the victim's copy dies by its clip here
        bool Told{};          // its death here told to the host
        uint64_t DeadSince{}; // dead here, its owner's death not heard yet
    };
    // The attacker, if that form is still the actor the move began with and this game's.
    [[nodiscard]] std::optional<OwnedActor> Find(const KillMoveAttacker& acAttacker) const noexcept;
    // True once the move is over here: its lease is let go.
    [[nodiscard]] bool Run(Move& aMove) noexcept;
    void EndPair(const Move& acMove) noexcept;
    // The claim held: the victim's copy dies by its own clip here (ReplayState::ClipKills), until the move is over.
    void DiesByItsClip(Move& aMove, bool aSet) noexcept;
    // True once a copy that died here has its owner's death, or was revived for an owner that lived.
    [[nodiscard]] bool DeathSettled(Move& aMove) noexcept;
    // True once the swing is over: swung or given up.
    [[nodiscard]] bool RunSwing(const PlainSwings::Swing& acSwing) noexcept;

    static constexpr uint64_t cOwnerDeathMs = 1500; // a copy dead by its clip, its owner's death never heard: it lived

    World& m_world;
    IActorBridge& m_actorBridge;
    std::vector<Move> m_moves;
    PlainSwings m_swings;
    std::vector<entt::scoped_connection> m_connections;
};
