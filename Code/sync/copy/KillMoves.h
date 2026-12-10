#pragma once

#include <copy/Animation.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <optional>
#include <vector>

class IActorBridge;
struct ActionEvent;
struct ActorLeftKillMoveEvent;
struct LockChangedEvent;
struct LockService;
struct NotifyLockRefused;
struct World;

struct RemoteAnimationComponent;

// A copy's kill move, each frame of its update (copy/Animation). It follows the host's Lock: with this game's own
// actor it is the real pair (StartPair 32803), between two copies their kill move flags, both in one frame (39004).
namespace CopyKillMove
{
// kWaiting while a yielded clip is leaving or a local pair waits on stream/graph; kDone otherwise.
[[nodiscard]] CopyAnimation::PairStart Update(World& aWorld, const CopyActor& acCopy, RemoteAnimationComponent& aAnim, uint64_t aTick) noexcept;
} // namespace CopyKillMove

// A copy died by its own kill-move clip (DeathCalls::KillByClip): the one moment the starter's game reports its death.
struct CopyKilledByClipEvent
{
    uint32_t FormId{};
    uint32_t KillerFormId{};
};

// Kill moves between games (docs/re/systems/kill-moves.md): five stateless handlers on Busy (HostLocks / LockService).
// The attacker's game asks on pair start, allows its victim copy to die by its clip while busy, reports the blow
// (ActorKillRequest + ragdoll), and releases on leaving its clip; on refusal it yields and tries a plain swing once.
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge, const LockService& acLocks) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    void OnAction(const ActionEvent& acAction) noexcept;
    void OnRefused(const NotifyLockRefused& acMessage) noexcept;
    void OnLock(const LockChangedEvent& acEvent) noexcept;
    void OnBlow(const CopyKilledByClipEvent& acEvent) noexcept;
    void OnLeft(const ActorLeftKillMoveEvent& acEvent) noexcept;
    [[nodiscard]] std::optional<OwnedActor> Own(uint32_t aSessionId) const noexcept;
    [[nodiscard]] std::optional<CopyActor> Copy(uint32_t aSessionId) const noexcept;

    World& m_world;
    IActorBridge& m_actorBridge;
    const LockService& m_locks;
    std::vector<entt::scoped_connection> m_connections;
};
