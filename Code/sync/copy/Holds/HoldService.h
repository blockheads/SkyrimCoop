#pragma once

#include <copy/Holds/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>
#include <Messages/CharacterMessages.h>

#include <NoCopyMove.h>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

struct DisconnectedEvent;
struct TransportService;
struct World;

// A hold as this game asked for it, shared by its guard and the service.
struct Hold::Record
{
    HoldService* pHolds{}; // null once the service is gone
    Payloads::Hold Asked;  // as asked, then as the host answered it (its HoldId, a refusal's Reason)
    State Current{};
    bool Kept{}; // its guard is still kept
};

// A hold as the host answered or ended it, on every game, once HoldService took it in: what its users go by.
struct HoldEvent
{
    enum class Outcome : uint8_t
    {
        kGranted,
        kRefused,
        kEnded,
    };

    Payloads::Hold Heard;
    Outcome State{};
};

// Holds on every game (HostHolds; docs/design/hold-parts.md; the guard's own code: Hold.cpp): asks the host for one, hears its answer, and releases it
// once its guard is dropped. A hold's taken members change games with it, the same on every game: the holder's
// game simulates them while it is held, the host's again as it ends. Every game keeps who holds what (ActionHolds)
// and hears each answer and end as a HoldEvent.
// What a hold is used for is its users': the host passes a holder's events for its held actors on to their owners
// (HostRouter's FromHolder: a kill move's kill).
struct HoldService
{
    HoldService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;

    NO_COPY_MOVE(HoldService);

    ~HoldService() noexcept;

    // acFor's action on aMembers has begun: asks the host for exactly them. Keep the hold; dropping it releases it.
    // Ended at once with no session.
    [[nodiscard]] Hold Ask(uint8_t aKind, const OwnedActor& acFor, uint64_t aTick, std::vector<HoldMember> aMembers) noexcept;

private:
    using HoldRecord = std::shared_ptr<Hold::Record>;
    friend class Hold;

    // acFor's session id, if it is this game's actor in the session (not a copy the engine gave its form id after).
    [[nodiscard]] std::optional<uint32_t> Mine(const OwnedActor& acFor) const noexcept;
    void OnHold(const NotifyHold& acMessage) noexcept;
    // This game's own hold the host tells of, null if it is another game's.
    [[nodiscard]] HoldRecord RecordOf(const Payloads::Hold& acHeard) const noexcept;
    void Granted(const Payloads::Hold& acHeard, const HoldRecord& acpMine) noexcept;
    void Refused(const Payloads::Hold& acHeard, const HoldRecord& acpMine) noexcept;
    void OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept;
    void OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept;
    // A hold's taken members are this game's from here (aMine), or another's: a copy here follows its new owner.
    // False: this game cannot simulate one.
    [[nodiscard]] bool Move(const Payloads::Hold& acHold, bool aMine, bool aForHold) noexcept;
    // Its guard dropped: over here, and the host is told.
    void Release(Hold::Record& aRecord) noexcept;
    // A record leaves m_holds with its last state: only pending and held ones are kept.
    void Close(Hold::Record& aRecord, Hold::State aState) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::vector<HoldRecord> m_holds;
    std::unordered_map<uint32_t, Payloads::Hold> m_live; // every game's holds as the host granted them, by hold id
    std::vector<entt::scoped_connection> m_connections;
};
