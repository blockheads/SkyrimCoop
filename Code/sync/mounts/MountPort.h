#pragma once
#include <mounts/MountTypes.h>

namespace Coop
{
// Re-resolve both handles for each call. Capture the interaction at attach, before quick seating can fail.
struct MountPort
{
    virtual ~MountPort() = default;
    [[nodiscard]] virtual SeatView Observe(WorldId aWorld, ActorLife aRider, ActorLife aHorse) const = 0;
    [[nodiscard]] virtual bool Start(const RidePress& aPress) = 0;
    virtual void EndPair(const Interaction& aLink) = 0;
    virtual void StopRiding(const Interaction& aLink) = 0;
    virtual void SetSteering(const Interaction& aLink, bool aEnabled) = 0;
    virtual void PutOnMount(const MountNodes& aNodes, const Boarding& aOffer) = 0;
    // Link shares the horse collision group and suppresses the rider capsule until seated.
    virtual void Link(const MountNodes& aNodes, ActionId aAction) = 0;
    virtual void SeatOnMount(const Saddle& aSeat) = 0;
    virtual void RestoreSlot(const Interaction& aDriver) = 0;
    virtual void UnbindGraph(const Saddle& aSeat) = 0;
    virtual void ReleaseController(const Saddle& aSeat) = 0;
    [[nodiscard]] virtual uint32_t Readers(const Saddle& aSeat) const = 0;
    virtual void DrainReaders() = 0;
};
} // namespace Coop
