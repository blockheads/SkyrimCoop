#pragma once
#include <head_tracking/TrackingPort.h>

namespace Coop::Tests
{
struct FakeTracking final : TrackingPort
{
    std::map<SubjectId, HeadObservation> sources;
    std::vector<GlanceCandidate> candidates;
    Gaze ambient;
    Looks shown;
    unsigned picks{}, cleared{};
    std::optional<HeadObservation> Observe(const ActorSource& aSource, ActorLife) const override
    {
        const auto it = sources.find(aSource.body.actor);
        if (it == sources.end())
            return {};
        return it->second;
    }
    Gaze Pick(const ActorSource&, bool aPlayer, ActorLife aHeld) override
    {
        ++picks;
        if (aPlayer)
            return ambient;
        const auto target = TrackingCallbacks::Glance(candidates, aHeld);
        return target == ActorLife{} ? Gaze{} : Gaze{target};
    }
    void Drop(const ActorSource&, ActorLife) override
    {
        ++cleared;
    }
    void Publish(const TrackingCallbacks&, WorldId, const Looks& aLooks) override
    {
        shown = aLooks;
    }
    void Clear(const TrackingCallbacks&) override
    {
        shown.clear();
    }
};
} // namespace Coop::Tests
