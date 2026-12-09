#pragma once

#include <copy/HandOver/Hold.h>
#include <core/ActorProof.h>
#include <core/Listen.h>
#include <Messages/CharacterMessages.h>

#include <NoCopyMove.h>

#include <memory>
#include <optional>
#include <vector>

struct DisconnectedEvent;
struct TransportService;
struct World;

// A hold as this game asked for it, shared by its guards and the service.
struct Hold::Record
{
    HoldService* pHolds{}; // null once the service is gone
    Payloads::Hold Asked;  // its kind, actor, tick and members
    uint32_t HoldId{};     // the host's, once held
    uint8_t Reason{};      // a refusal's
    State Current{};
    uint32_t Guards{};
};

// Holds on every game (HostHolds; docs/design/hold-parts.md): asks the host for one, hears its answer, and releases it
// once its last guard is dropped. A hold's taken members change games with it, the same on every game: the holder's
// game simulates them while it is held, the host's again as it ends. Every game keeps who holds what (ActionHolds).
// What a hold is used for is its users': the host passes a holder's events for its held actors on to their owners
// (HostRouter's FromHolder: a kill move's kill).
struct HoldService
{
    HoldService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;

    NO_COPY_MOVE(HoldService);

    ~HoldService() noexcept;

    // acFor's action on aMembers has begun: asks the host for exactly them. Keep the hold; dropping it releases it.
    // Ended at once with no session, or for a repeat of a kept hold (same kind, actor and members), asked again.
    [[nodiscard]] Hold Ask(uint8_t aKind, const OwnedActor& acFor, uint64_t aTick, std::vector<HoldMember> aMembers) noexcept;

private:
    using HoldRecord = std::shared_ptr<Hold::Record>;
    friend class Hold;

    // acFor's session id, if it is this game's actor in the session (not a copy the engine gave its form id after).
    [[nodiscard]] std::optional<uint32_t> Mine(const OwnedActor& acFor) const noexcept;
    // The hold its feature still keeps for the same action (a second swing in a running pair, a retried get-on).
    [[nodiscard]] HoldRecord Kept(uint8_t aKind, uint32_t aForId, const std::vector<HoldMember>& acMembers) const noexcept;
    void Send(const Hold::Record& acRecord) noexcept;
    void OnHold(const NotifyHold& acMessage) noexcept;
    void OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept;
    // Its taken members are this game's from here (aMine), or another's: a copy here follows its new owner. False:
    // this game cannot simulate one.
    [[nodiscard]] bool Move(const std::vector<HoldMember>& acMembers, bool aMine, bool aForHold) noexcept;
    // Its last guard dropped: over here, and the host is told.
    void Release(Hold::Record& aRecord) noexcept;
    // A record leaves m_holds with its last state: only pending and held ones are kept.
    void Close(Hold::Record& aRecord, Hold::State aState) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::vector<HoldRecord> m_holds;
    std::vector<entt::scoped_connection> m_connections;
};
