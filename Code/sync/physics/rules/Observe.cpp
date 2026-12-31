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

namespace
{
std::optional<BodyChange> ObserveObject(const BodyRead& aRead, const BodyTrack* apTrack, const BodyObservation& aFacts)
{
    if (aRead.held)
        return {};
    const bool active = apTrack && !apTrack->resting;
    // A real reference placement can supersede a guest push. Small moves
    // while following that very stream are the normal body-to-node update.
    if (aFacts.host && ReferencePlaced(aRead) &&
        (!apTrack || !SamePose(apTrack->latest, aRead.sample, active ? 16.f : 0.5f, active ? 4.f : 0.01f)))
        return BodyChange::Place;
    // While a rest settles, a touch is new motion only if it moved this body off that rest. Any other is an earlier
    // pose's or the placement's own contact.
    const bool off = !aFacts.settling || (aFacts.reached && aFacts.moved);
    const bool ours = active && apTrack->writer == aFacts.here;
    if (!ours && ((off && aRead.touched) || aFacts.released))
        return BodyChange::Touch;
    if (!active && off && (aFacts.moved || !apTrack) && aFacts.contact)
        return BodyChange::Spread;
    if (active || aFacts.settling || !aFacts.host)
        return {};
    if (aFacts.moved)
        return BodyChange::Wake;
    if (aFacts.newObject && aRead.changed && !aRead.awake && !aRead.followed)
        return BodyChange::Place;
    return {};
}

std::optional<BodyChange> ObserveActor(const BodyRead& aRead, const BodyTrack* apTrack, const BodyObservation& aFacts)
{
    const auto phase = aRead.sample.phase;
    const bool dragged = apTrack && apTrack->dragger != ActorLife{};
    if (phase == BodyPhase::Dead && aRead.held && !dragged)
        return BodyChange::Drag;
    if (dragged && !apTrack->resting && apTrack->writer == aFacts.here && !aRead.held)
        return BodyChange::Release;
    if (!aFacts.owner)
        return {};
    if (phase == BodyPhase::Standing)
        return apTrack && apTrack->latest.phase != BodyPhase::Dead ? std::optional{BodyChange::Stand} : std::nullopt;
    const bool moved = !aFacts.settling && aFacts.moved;
    if (!apTrack || apTrack->latest.phase != phase || (apTrack->resting && moved))
        return BodyChange::Wake;
    return {};
}
} // namespace

std::optional<BodyChange> ObserveBody(const BodyRead& aRead, const BodyTrack* apTrack, const BodyObservation& aFacts)
{
    return aRead.sample.phase == BodyPhase::Loose ? ObserveObject(aRead, apTrack, aFacts)
                                                  : ObserveActor(aRead, apTrack, aFacts);
}
} // namespace Coop
