#pragma once

#include <core/Listen.h>
#include <actorstate/ActorStatePart.h>
#include <Values/RecordPart.h>

#include <NoCopyMove.h>

#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class IActorBridge;
struct BusyChangedEvent;
struct World;
struct TransportService;
struct CopyRecords;
struct UpdateEvent;
struct DisconnectedEvent;

// Actors' state beside their graph as a record part: owners declare, copies apply (one-simulator.md piece 2,
// docs/re/systems/actor-state.md). Their factions and name are rows (Code/engine/Copy/Factions.cpp, Names.cpp).
struct ActorStateService
{
    ActorStateService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, IActorBridge& aActorBridge, CopyRecords& aRecords) noexcept;
    ~ActorStateService() noexcept;

    NO_COPY_MOVE(ActorStateService);

    // One of this game's actors' state now; aLast: its last part, whose hands stay while they move.
    [[nodiscard]] ActorStatePart ReadPart(uint32_t aFormId, const ActorStatePart* apLast = nullptr) const noexcept;

private:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnBusy(const BusyChangedEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void ApplyKillMoves() noexcept;
    struct Applied
    {
        bool Done;                     // false: looked at again next frame (its stream behind it, hands mid-animation,
                                       // a kill move its owner left while its pair still plays)
        std::vector<uint32_t> Missing; // the session ids it names that are not here
    };
    // The record's part of aId on its copy.
    [[nodiscard]] Applied TryApply(uint32_t aId) noexcept;

    World& m_world;
    TransportService& m_transport;
    IActorBridge& m_actorBridge;
    CopyRecords& m_records;

    // Copies whose newest part waits for their stream.
    std::set<uint32_t> m_due;
    // Copies whose Busy(kKillMove) flag needs entering or leaving.
    std::set<uint32_t> m_busyKillMoves;
    // Owned actors currently in a kill move (to emit ActorLeftKillMoveEvent when they leave).
    std::unordered_set<uint32_t> m_ownedInKillMove;
    // Copies whose hands were put right: seconds since (a refused draw is tried again, ActorStateRules::kHandsRetry).
    std::unordered_map<uint32_t, double> m_handsTried;

    std::vector<entt::scoped_connection> m_connections;
};
