#pragma once
#include <head_tracking/TrackingCallbacks.h>

namespace Coop
{
struct TrackingPort
{
    virtual ~TrackingPort() = default;
    virtual std::optional<HeadObservation> Observe(const ActorSource& aSource, ActorLife aProjected) const = 0;
    virtual Gaze Pick(const ActorSource& aSource, bool aPlayer, ActorLife aHeld) = 0;
    virtual void Drop(const ActorSource& aSource, ActorLife aPrevious) = 0;
    virtual void Publish(const TrackingCallbacks& aInput, WorldId aWorld, const Looks& aLooks) = 0;
    virtual void Clear(const TrackingCallbacks& aInput) = 0;
};
} // namespace Coop
