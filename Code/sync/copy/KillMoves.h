#pragma once

#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <optional>
#include <vector>

class IActorBridge;
struct ActionEvent;
struct ActorLeftKillMoveEvent;
struct BusyChangedEvent;
struct BusyService;
struct NotifyBusyRefused;
struct World;

// A copy died by its own kill-move clip (DeathCalls::KillByClip): the one moment the starter's game reports its death.
struct CopyKilledByClipEvent
{
    uint32_t FormId{};
    uint32_t KillerFormId{};
};

// Kill moves between games (docs/re/systems/kill-moves.md): five stateless handlers on Busy (HostBusy / BusyService).
// The attacker's game asks on pair start, allows its victim copy to die by its clip while busy, reports the blow
// (ActorKillRequest + ragdoll), and releases on leaving its clip; on refusal it yields and tries a plain swing once.
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge, const BusyService& acBusy) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    void OnAction(const ActionEvent& acAction) noexcept;
    void OnRefused(const NotifyBusyRefused& acMessage) noexcept;
    void OnBusy(const BusyChangedEvent& acEvent) noexcept;
    void OnBlow(const CopyKilledByClipEvent& acEvent) noexcept;
    void OnLeft(const ActorLeftKillMoveEvent& acEvent) noexcept;
    [[nodiscard]] std::optional<OwnedActor> Own(uint32_t aSessionId) const noexcept;
    [[nodiscard]] std::optional<CopyActor> Copy(uint32_t aSessionId) const noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    const BusyService& m_busy;
    std::vector<entt::scoped_connection> m_connections;
};
