#pragma once

#include <copy/HandOver/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>
#include <Messages/CharacterMessages.h>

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

// Holds on every game (HostHolds; docs/design/hold-parts.md): the holder's game takes a hold's taken members, the
// others give them up; a held copy killed there is dead everywhere, its ragdoll the holder's; let go, the hold ends
// as one (HoldEndRequest). Every game keeps the answers (ActionHolds).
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
    using HoldRecord = std::shared_ptr<Hold::Record>;

    void Ask(const Hold::Record& acRecord) noexcept;
    // acFor's session id, if it is this game's actor in the session.
    [[nodiscard]] std::optional<uint32_t> ForId(const OwnedActor& acFor) const noexcept;
    [[nodiscard]] entt::entity EntityOf(uint32_t aSessionId) const noexcept;
    [[nodiscard]] HoldRecord Asked(const Payloads::Hold& acHold) const noexcept;

    // The host's answers.
    void OnHold(const NotifyHold& acMessage) noexcept;
    void OnRefused(const NotifyHoldRefused& acMessage) noexcept;
    void OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept;
    // A hold of this game's actor: its taken members are this game's from here.
    void OnOurs(const NotifyHold& acMessage) noexcept;
    // Another game's: its taken members are that game's, and a hold of ours on one of them is over.
    void OnOthers(const NotifyHold& acMessage) noexcept;
    // False: this game cannot simulate it (gone since it asked, a player's summon).
    [[nodiscard]] bool Take(Hold::Member& aMember) noexcept;

    // While held: a member's copy dies by its own clip here (ReplayState::ClipKills); one that died is told to the
    // host, and its ragdoll is this game's.
    void DiesHere(const Hold::Record& acRecord, bool aSet) noexcept;
    void RunDeaths(Hold::Record& aRecord) noexcept;

    // Its feature let it go: ended once it can be (TryEnd).
    void LetGo(Hold::Record& aRecord) noexcept;
    // Asks the host to end it once the ragdolls it took rest and its taken members' graphs ran an update more.
    void TryEnd(Hold::Record& aRecord) noexcept;
    void AskEnd(Hold::Record& aRecord) noexcept;
    // The only way out of m_holds.
    void End(const HoldRecord& acpRecord) noexcept;

    // The holder's game killed this game's actor: it dies here by that word (ReplayState::WordKills).
    void OnHoldKill(const NotifyHoldKill& acMessage) noexcept;
    void RunWords() noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    struct Word
    {
        uint32_t VictimId{};
        uint32_t KillerId{};
        bool Waited{};
    };
    friend class Hold;

    World& m_world;
    TransportService& m_transport;
    IActorBridge& m_actorBridge;
    std::vector<HoldRecord> m_holds;
    std::vector<Word> m_words; // kill words for this game's actors, waiting on their own clips
    std::vector<entt::scoped_connection> m_connections;
};
