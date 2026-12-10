#pragma once

#include <Values/ActionEvent.h>
#include <copy/Animation.h>
#include <core/ActorProof.h>
#include <core/Listen.h>

#include <NoCopyMove.h>

#include <cstdint>
#include <optional>
#include <vector>

class IActorBridge;
struct ActorLeftKillMoveEvent;
struct LockChangedEvent;
struct LockService;
struct World;

struct RemoteAnimationComponent;

// A copy's kill move, each frame of its update (copy/Animation). It follows the host's Lock: with this game's own
// actor it is the real pair (StartPair 32803), between two copies their kill move flags, both in one frame (39004).
namespace CopyKillMove
{
// kWaiting while a local pair waits on stream/graph; kDone otherwise.
[[nodiscard]] CopyAnimation::PairStart Update(World& aWorld, const CopyActor& acCopy, RemoteAnimationComponent& aAnim, uint64_t aTick) noexcept;
} // namespace CopyKillMove

// A local actor's kill move deferred in StartPair (32803) until the host grants Lock(kKillMove).
struct KillMoveAskEvent
{
    ActionEvent Action{};
};

// A copy died by its own kill-move clip (DeathCalls::KillByClip): the one moment the starter's game reports its death.
struct CopyKilledByClipEvent
{
    uint32_t FormId{};
    uint32_t KillerFormId{};
};

// Kill moves between games (docs/re/systems/kill-moves.md): four stateless handlers on Lock (HostLocks / LockService).
// StartPair (32803) defers a local kill move until the host grants the lock (meanwhile Skyrim's 42350 starts a plain
// swing wind-up at 0 ms); on grant, the attacker starts the real pair, allows its victim copy to die by its clip,
// reports the blow (ActorKillRequest + ClaimRagdoll), and releases on leaving its clip.
struct KillMoveService
{
    KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge, const LockService& acLocks) noexcept;

    ~KillMoveService() noexcept = default;
    NO_COPY_MOVE(KillMoveService);

private:
    void OnAsk(const KillMoveAskEvent& acEvent) noexcept;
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
