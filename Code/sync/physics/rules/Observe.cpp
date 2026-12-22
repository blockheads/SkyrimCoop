#include <algorithm>
#include <cmath>
#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>
#include <utility>

namespace Coop
{
PushStep CapsulePush(bool aCopy, bool aPlayer, bool aInHand, bool aHeldElsewhere)
{
    if (aHeldElsewhere || (aCopy && !aInHand))
        return PushStep::Ignore;
    return aPlayer && !aInHand ? PushStep::Touch : PushStep::Native;
}

void SupportHold(BodyCommand& aCommand, const BodyRead& aRead, const Pose& aPose)
{
    if (aRead.held || !aPose.tick || aRead.sample.parts.size() != 1)
        return;
    // Keep a stationary hold supported without putting a temporary keyframe
    // into a native save. A busy island can wake the held reference again.
    auto target = aRead.sample;
    target.parts.front() = {{aPose.x, aPose.y, aPose.z}, aPose.rotation};
    if (!SamePose(aRead.sample, target, 0.1f, 0.002f))
    {
        aCommand.write = BodyWrite::PlaceAsleep;
        aCommand.root = target.root;
        aCommand.parts = std::move(target.parts);
    }
    else if (aRead.awake)
        aCommand.write = BodyWrite::Sleep;
}

bool InMotion(const BodySample& aSample)
{
    return std::ranges::any_of(aSample.parts, [](const auto& aPart) {
        const auto& v = aPart.linear;
        const auto& w = aPart.angular;
        return std::hypot(v.x, v.y, v.z) >= 2.f || std::hypot(w.x, w.y, w.z) >= 0.1f;
    });
}

bool ReferencePlaced(const BodyRead& aRead)
{
    return (aRead.placed && !aRead.followed) || aRead.followApart > kFollowApart;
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
        // A real reference placement can supersede a guest push. Small moves
        // while following that very stream are the normal body-to-node update.
        if (aFacts.host && ReferencePlaced(aRead) &&
            (!apTrack || !SamePose(apTrack->latest, aRead.sample, active ? 16.f : 0.5f, active ? 4.f : 0.01f)))
            return BodyChange::Place;
        // While a rest settles, a touch or a knock by a body this game moves is new motion only if this game's body had
        // already reached that rest and it moved it off it; otherwise it is a stale touch at an earlier pose or the
        // place's own contact (push_mixed 20261221-032028, 045212, 071704, 143758).
        const bool off = !aFacts.settling || (aFacts.reached && aFacts.moved);
        if (!ours && ((off && aRead.touched) || aFacts.released))
            return BodyChange::Touch;
        if (!active && off && (aFacts.moved || !apTrack) && aFacts.contact)
            return BodyChange::Spread;
        if (active || aFacts.settling)
            return {};
        if (aFacts.host && aFacts.moved)
            return BodyChange::Wake;
        if (aFacts.host && aFacts.newObject && aRead.changed && !aRead.awake && !aRead.followed)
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
