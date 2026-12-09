#pragma once

#include <copy/HandOver/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <vector>

class IActorBridge;
struct ActionEvent;
struct DisconnectedEvent;
struct NotifyHold;
struct NotifyHoldEnd;
struct NotifyHoldKill;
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

// A kill move this game's actor starts on an actor it does not own, as a hold (HoldService::Ask;
// docs/re/systems/kill-moves.md). Refused, the pair ends here. Held, its victim's copy killed here is dead on every
// game (HoldKillRequest) and its ragdoll this game's, physics keeping the hold until it rests.
// The victim's own game: its actor dies by its holder's word (NotifyHoldKill; ReplayState::WordKills).
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    void OnAction(const ActionEvent& acAction) noexcept;
    void OnHold(const NotifyHold& acMessage) noexcept;
    void OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept;
    void OnHoldKill(const NotifyHoldKill& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    // A kill move one of this game's actors began on another game's actor.
    struct Move
    {
        Hold Held;
        KillMoveAttacker Attacker;
        uint32_t VictimId{};
        uint32_t VictimFormId{};
        uint32_t ActionId{};
        bool DiesHere{}; // its victim's copy dies by its own clip here (ReplayState::ClipKills), while held
        bool Killed{};   // and did: the host told, its ragdoll this game's
    };
    // A death of this game's actor on its holder's game, waiting on its own half of the clip.
    struct Word
    {
        uint32_t VictimId{};
        uint32_t KillerId{};
        bool Waited{};
    };
    // True once the word is done: killed, dead already, or not this game's any more.
    [[nodiscard]] bool RunWord(Word& aWord) noexcept;
    // The attacker, if that form is still the actor the move began with and this game's.
    [[nodiscard]] std::optional<OwnedActor> Find(const KillMoveAttacker& acAttacker) const noexcept;
    // True once the move is over here: its hold is let go.
    [[nodiscard]] bool Run(Move& aMove) noexcept;
    void EndPair(const Move& acMove) noexcept;
    // The move's hold is let go: its victim's copy no longer dies by its clip.
    void Over(const Move& acMove) noexcept;
    // True once the swing is over: swung or given up.
    [[nodiscard]] bool RunSwing(const PlainSwings::Swing& acSwing) noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    std::vector<Move> m_moves;
    PlainSwings m_swings;
    std::vector<Word> m_words;
    std::vector<entt::scoped_connection> m_connections;
};
