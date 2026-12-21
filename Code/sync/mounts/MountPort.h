#pragma once
#include <mounts/CopyExitTypes.h>
#include <mounts/MountTypes.h>
#include <span>
#include <vector>

namespace Coop
{
// Re-resolve both handles for each call. Capture the interaction at attach, before quick seating can fail.
struct MountPort
{
    virtual ~MountPort() = default;
    virtual void Publish(WorldId aWorld, std::span<const ActorSource> aSources, uint64_t aNow) = 0;
    [[nodiscard]] virtual std::optional<ActorSource> Source(WorldId aWorld, ActorLife aHorse) const = 0;
    [[nodiscard]] virtual HorseSurvey Horses() const = 0;
    // Register an existing reciprocal interaction without starting or seating the rider again.
    [[nodiscard]] virtual std::optional<Interaction> Adopt(const MountNodes& aNodes, const RidePress& aPress) = 0;
    [[nodiscard]] virtual SeatView Observe(WorldId aWorld, ActorLife aRider, ActorLife aHorse) const = 0;
    virtual void EndPair(const Interaction& aLink) = 0;
    virtual void EndHorsePair(const Interaction& aDriver) = 0;
    // Release a copy in its exit clip or a seated passenger without forcing a standing pose.
    virtual void LeaveSaddle(const Interaction& aLink) = 0;
    // Exits replay kept from lowering a copy's sit (CopyExits), each once; then the copy as the main thread sees it.
    [[nodiscard]] virtual std::vector<CopyExit> TakeCopyExits() = 0;
    [[nodiscard]] virtual ExitReading ReadCopyExit(const ActorKey& aCopy) const = 0;
    // 39912 with sit state 0, as its exit clip's end (42835) would have: its bones back.
    virtual void FinishCopyExit(const ActorKey& aCopy) = 0;
    [[nodiscard]] virtual SeatView ObserveLanding(const ActorKey& aRider) const = 0;
    virtual void ResetPassengerPose(const ActorKey& aRider) = 0;
    virtual void StopRiding(const Interaction& aLink) = 0;
    // A copy can already be detached. Its old interaction identifies the two lives.
    virtual void LandRider(const Interaction& aLink) = 0;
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
    // Includes attachments made since the last frame. A withdrawn native view has no callable links.
    [[nodiscard]] virtual std::vector<Interaction> Links(WorldId aWorld) const = 0;
    virtual void Retire(WorldId aWorld) = 0;
};
} // namespace Coop
