#pragma once

#include <copy/HandOver/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>
#include <Structs/CharacterMessages.h>

#include <NoCopyMove.h>

#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

class IActorBridge;
struct DisconnectedEvent;
struct TransportService;
struct UpdateEvent;
struct World;

// Action holds on every game (HostHolds; one-simulator.md, "Action holds"): the holder's game takes a hold's taken
// members, the others give them up; the holder gives each back; every game keeps the answers (ActionHolds).
struct HoldService
{
    HoldService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, IActorBridge& aActorBridge) noexcept;

    NO_COPY_MOVE(HoldService);

    ~HoldService() noexcept;

    // acFor's action on aTargets has begun: holds exactly them from the host. Keep the hold; letting it go gives them
    // back. Ended at once with no session, or for a repeat of a live hold (same kind, actor and targets).
    [[nodiscard]] Hold Borrow(uint8_t aKind, const OwnedActor& acFor, uint64_t aTick, std::vector<Hold::Target> aTargets) noexcept;
    // A hold the host granted for acFor that this game did not ask for (a passenger handed the reins), or an ended hold.
    [[nodiscard]] Hold Adopt(uint8_t aKind, const OwnedActor& acFor) noexcept;

private:
    // Gives it back at the next update after its next recorded graph update (aNow: at once), its ops first, then
    // aBefore (the feature's own message).
    void GiveBack(uint32_t aSessionId, bool aNow, std::function<void()> aBefore = {}) noexcept;
    void Ask(const Hold::Record& acRecord) noexcept;
    // acFor's session id, if it is this game's actor in the session.
    [[nodiscard]] std::optional<uint32_t> ForId(const OwnedActor& acFor) const noexcept;
    void OnHold(const NotifyHold& acMessage) noexcept;
    void OnRefused(const NotifyHoldRefused& acMessage) noexcept;
    void TakeMember(const Payloads::HoldMember& acMember, const NotifyHold& acHold) noexcept;
    void OnGiveBack(const NotifyActorGiveBack& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    // The holder's game killed this game's actor: it dies here by that word (ReplayState::WordKills).
    void OnHoldKill(const NotifyHoldKill& acMessage) noexcept;
    void RunWords() noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    struct Held
    {
        uint32_t HoldId{};
        bool Took{}; // a copy here until the hold: given up again with its give-back
    };
    // A give-back names the hold held when it was asked; one asked before its hold was heard (a dismount before the
    // ride's answer) takes the next hold heard for it, or is dropped (the ride refused).
    struct Pending
    {
        uint32_t SessionId{};
        uint32_t HoldId{};
        uint64_t Asked{};
        uint32_t FormId{}; // 0: not this game's (its hold not heard yet)
        uint64_t Since{};  // its graph updates recorded when asked
        bool Now{};
        bool Waited{}; // an update has passed since it was asked
        std::function<void()> Before;
    };
    void RunGiveBacks() noexcept;
    friend class Hold;
    using HoldRecord = std::shared_ptr<Hold::Record>;
    [[nodiscard]] std::vector<HoldRecord>::iterator HoldOf(const Payloads::Hold& acHold) noexcept;
    void OnHeld(const NotifyHold& acMessage) noexcept;
    void OnOrphaned(const NotifyHold& acMessage) noexcept;
    // The actor is held here under that hold.
    [[nodiscard]] bool HeldIn(uint32_t aSessionId, uint32_t aHoldId) const noexcept;
    void Return(Hold::Record& aRecord) noexcept;
    // Its feature let it go: its members go back now, or once the ragdolls it took rest.
    void LetGo(Hold::Record& aRecord) noexcept;
    // A member's copy dies by its own clip here while held (ReplayState::ClipKills).
    void DiesHere(const Hold::Record& acRecord, bool aSet) noexcept;
    // A member's copy died here: the host is told, and its ragdoll is this game's.
    void RunDeaths(Hold::Record& aRecord) noexcept;
    [[nodiscard]] bool Settled(const Hold::Record& acRecord) const noexcept;
    struct Word
    {
        uint32_t VictimId{};
        uint32_t KillerId{};
        bool Waited{};
    };
    [[nodiscard]] entt::entity EntityOf(uint32_t aSessionId) const noexcept;

    World& m_world;
    TransportService& m_transport;
    IActorBridge& m_actorBridge;
    std::unordered_map<uint32_t, Held> m_held;
    std::vector<Pending> m_giveBacks;
    std::vector<HoldRecord> m_holds;
    std::vector<Word> m_words; // kill words for this game's actors, waiting on their own clips
    std::vector<entt::scoped_connection> m_connections;
};
