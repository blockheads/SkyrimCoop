#include <algorithm>
#include <cmath>
#include <physics/rules/Observe.h>

namespace Coop
{
bool InMotion(const BodySample& aSample)
{
    return std::ranges::any_of(aSample.parts, [](const auto& aPart) {
        const auto& v = aPart.linear;
        const auto& w = aPart.angular;
        return std::hypot(v.x, v.y, v.z) >= 2.f || std::hypot(w.x, w.y, w.z) >= 0.1f;
    });
}

std::optional<BodyChange> ObserveBody(const BodyRead& aRead, const BodyTrack* apTrack,
                                      const BodyObservation& aFacts)
{
    const auto phase = aRead.sample.phase;
    const bool active = apTrack && !apTrack->resting;
    const bool ours = active && apTrack->writer == aFacts.here;
    if (phase == BodyPhase::Loose)
    {
        if (aRead.held)
            return {};
        if (!ours && (aRead.touched || aFacts.released))
            return BodyChange::Touch;
        if (active || aFacts.settling)
            return {};
        if (aFacts.moved && aFacts.contact)
            return BodyChange::Spread;
        if (aFacts.host && aFacts.moved)
            return BodyChange::Wake;
        if (aFacts.host && aFacts.newObject && !aRead.awake)
            return BodyChange::Place;
        return {};
    }

    if (phase == BodyPhase::Dead && aRead.held && (!apTrack || apTrack->dragger == ActorLife{}))
        return BodyChange::Drag;
    if (ours && apTrack->dragger != ActorLife{} && !aRead.held)
        return BodyChange::Release;
    if (!aFacts.owner)
        return {};
    if (phase == BodyPhase::Standing)
    {
        if (apTrack && apTrack->latest.phase != BodyPhase::Dead)
            return BodyChange::Stand;
        return {};
    }
    if (!apTrack || apTrack->latest.phase != phase ||
        (apTrack->resting && (!aFacts.settling && aFacts.moved)))
        return BodyChange::Wake;
    return {};
}
} // namespace Coop
