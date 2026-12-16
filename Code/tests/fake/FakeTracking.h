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
    unsigned picks{};
    [[nodiscard]] std::optional<HeadObservation> Observe(const ActorSource& aSource, ActorLife) const override
    {
        const auto it = sources.find(aSource.body.actor);
        if (it == sources.end())
            return {};
        return it->second;
    }
    Gaze Pick(const ActorSource&, GlanceStep aStep, ActorLife aHeld) override
    {
        ++picks;
        if (aStep == GlanceStep::AskNative)
            return ambient;
        const auto target = TrackingCallbacks::Glance(candidates, aHeld);
        return target == ActorLife{} ? Gaze{} : Gaze{target};
    }
    // 38009 clears the default itself when a player in that slot goes unseen.
    void Process(ActorLife aOwner, bool aDetected)
    {
        if (TrackingCallbacks::AskDetection(false) && !aDetected)
            sources.at(aOwner.actor).slots[0].reset();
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
