#pragma once
#include <head_tracking/TrackingCallbacks.h>

namespace Coop
{
struct TrackingPort
{
    virtual ~TrackingPort() = default;
    [[nodiscard]] virtual std::optional<HeadObservation> Observe(const ActorSource& aSource, ActorLife aProjected) const = 0;
    virtual Gaze Pick(const ActorSource& aSource, GlanceStep aStep, ActorLife aHeld) = 0;
    virtual void Publish(const TrackingCallbacks& aInput, WorldId aWorld, const Looks& aLooks) = 0;
    virtual void Clear(const TrackingCallbacks& aInput) = 0;
};
} // namespace Coop
