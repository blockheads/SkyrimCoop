#pragma once
#include <death/DeathTypes.h>

namespace Coop
{
// Only the installed world, between frames. A replacement cannot touch the old camera or actors.
struct DeathPort
{
    virtual ~DeathPort() = default;
    virtual void HoldReload(bool aHold) = 0;
    [[nodiscard]] virtual std::optional<DeathObservation> Observe() const = 0;
    [[nodiscard]] virtual uint32_t DeathControls() const = 0;
    [[nodiscard]] virtual uint32_t MovementControl() const = 0;
    [[nodiscard]] virtual uint32_t EnabledControls() const = 0;
    virtual void Toggle(uint32_t aFlags, bool aEnable) = 0;
    [[nodiscard]] virtual std::optional<Destination> Position(const ActorKey* apCopy) const = 0;
    [[nodiscard]] virtual bool Watch(const ActorKey& aTarget) = 0;
    virtual void ClearWatch(bool aReplaced) = 0;
    virtual void KeepOutside() = 0;
    virtual void HideBody(bool aHidden) = 0;
    [[nodiscard]] virtual bool Commands(const ActorKey& aCopy) const = 0;
    virtual void ReturnCaster(const ActorKey& aCopy, ActorLife aNext) = 0;
    virtual void Dismiss(const ActorKey* apCopy) = 0;
    [[nodiscard]] virtual bool RestoreDeath() = 0;
    [[nodiscard]] virtual bool Revive() = 0;
    [[nodiscard]] virtual bool RemoveRagdoll() = 0;
    [[nodiscard]] virtual bool ShowDeath(const ActorKey& aCopy, bool aLive) = 0;
};
} // namespace Coop
