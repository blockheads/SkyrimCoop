#pragma once

#include <copy/HandOver/Lease.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <physics/BodyPrediction.h>
#include <physics/BodyRead.h>
#include <Structs/BodyFrame.h>

#include <NoCopyMove.h>

#include <optional>
#include <utility>

#include <vector>

class IActorBridge;
struct ActionEvent;
struct DisconnectedEvent;
struct UpdateEvent;
struct World;

// This game's actor that began a kill move, by session id: its form id is its own only while the two still match.
struct KillMoveAttacker
{
    uint32_t SessionId{};
    uint32_t FormId{};
};

// Whom a kill move is on: an NPC is taken (this game's while the move runs, so it dies here at its blow); another
// player's character is locked (in one pair at a time) and never changes owner.
enum class KillMoveVictim : uint8_t
{
    kNpc,
    kPlayer,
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

// A taken victim that died: this game keeps it until its body rests, then gives it back where it lies, so the host
// takes a still corpse (kill-moves.md, "The holder keeps the corpse").
struct KeptCorpse
{
    // A body that never sleeps (still falling, pushed about) goes back by then: past twice the slowest fall measured.
    static constexpr uint64_t cRestBoundMs = 10000;

    enum class Step : uint8_t
    {
        kKeep,
        kRested, // every simulated body asleep: given back with its rest
        kGiveUp, // past the bound: given back as it is
    };
    // Its ragdoll's rest once every dynamic body sleeps (Havok's island deactivation, 25850) or keeps one pose
    // (BodyPrediction::Still: powered joints keep a dead ragdoll's island awake), each where it lies, by index (none
    // dynamic: empty, an animated death); none while one moves. aStill: each body's count, read every update.
    [[nodiscard]] static std::optional<std::vector<BodyPose>> RestOf(const std::vector<std::pair<uint8_t, BodyRead>>& acBodies,
                                                                     std::vector<BodyPrediction::Still>& aStill, uint64_t aNow) noexcept
    {
        std::vector<BodyPose> rests;
        bool moving = false;
        for (const auto& [cIndex, cRead] : acBodies)
        {
            if (!cRead.Dynamic)
                continue;
            if (aStill.size() <= cIndex)
                aStill.resize(cIndex + 1);
            const BodyFrame cFrame{.Key = {.Index = cIndex}, .Position = cRead.Position, .Rotation = cRead.Rotation};
            moving |= aStill[cIndex].Read(cFrame, aNow) ? false : cRead.Active;
            rests.push_back({.Key = cFrame.Key, .Position = cRead.Position, .Rotation = cRead.Rotation});
        }
        return moving ? std::nullopt : std::optional(std::move(rests));
    }
    [[nodiscard]] static constexpr Step Next(bool aAtRest, uint64_t aDiedAt, uint64_t aNow) noexcept
    {
        if (aAtRest)
            return Step::kRested;
        return aNow >= aDiedAt + cRestBoundMs ? Step::kGiveUp : Step::kKeep;
    }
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

    // A kill move one of this game's actors began on another game's actor.
    struct Move
    {
        Lease Claim;
        KillMoveAttacker Attacker;
        uint32_t VictimFormId{};
        uint32_t ActionId{};
        KillMoveVictim Victim{};
        uint64_t DiedAt{}; // its taken victim seen dead, its pair over: kept until it rests
        std::vector<BodyPrediction::Still> Still; // its victim's bodies' own stillness meanwhile
    };
    // The attacker, if that form is still the actor the move began with and this game's.
    [[nodiscard]] std::optional<OwnedActor> Find(const KillMoveAttacker& acAttacker) const noexcept;
    // True once the move is over here: its lease is let go.
    [[nodiscard]] bool Run(Move& aMove) noexcept;
    void EndPair(const Move& acMove) noexcept;
    // True once its dead victim's body rests (or past the bound): its rest declared, then the lease let go.
    [[nodiscard]] bool KeepCorpse(Move& aMove) noexcept;
    // True once the swing is over: swung or given up.
    [[nodiscard]] bool RunSwing(const PlainSwings::Swing& acSwing) noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    std::vector<Move> m_moves;
    PlainSwings m_swings;
    std::vector<entt::scoped_connection> m_connections;
};
