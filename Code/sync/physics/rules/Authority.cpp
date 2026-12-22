#include <algorithm>
#include <core/rules/Location.h>
#include <physics/rules/Authority.h>
#include <utility>

namespace Coop
{
bool AcceptBodySample(const BodyTrack* apTrack, PlayerId aWriter, const BodySample& aSample, bool aIndoors)
{
    if (!apTrack || apTrack->resting || apTrack->writer != aWriter)
        return false;
    const auto& last = apTrack->latest;
    return aSample.id == last.id && aSample.action == last.action && aSample.tick > last.tick &&
           aSample.phase == last.phase && aSample.parts.size() == last.parts.size() &&
           Adjoins(last.root, aSample.root, aIndoors) && ValidBody(aSample);
}

BodyTrack SetDown(BodySample aSample, PlayerId aHost)
{
    for (auto& part : aSample.parts)
        part.linear = part.angular = {};
    return {std::move(aSample), aHost, true};
}

std::optional<BodyTrack> DecideBody(const BodyFacts& aFacts, const BodyTrack* apTrack, const BodyEdit& aEdit)
{
    const auto& sample = aEdit.sample;
    const auto sender = aFacts.sender;
    const bool loose = sample.phase == BodyPhase::Loose;
    const bool dead = sample.phase == BodyPhase::Dead;
    if (!ValidBody(sample) || sender == PlayerId{} || (apTrack && apTrack->latest.id != sample.id))
        return {};
    if (loose)
    {
        if (aFacts.parts != sample.parts.size() ||
            (aFacts.item && (!aFacts.item->present || aFacts.item->grip || sample.action < aFacts.item->pose.action)))
            return {};
    }
    else if (aFacts.returning || aFacts.dead != dead || aFacts.owner == PlayerId{})
        return {};

    const auto initial = aFacts.item ? aFacts.item->pose.action : ActionId{};
    const auto seen = apTrack ? apTrack->latest.action : std::max(initial, aFacts.barrier);
    // A joiner's native save can contain the pose with no corresponding body action.
    const bool fromSave = aFacts.joinedAt >= aFacts.barrier && sample.action == initial;
    // Reliable rests arrive in order. A loose object at rest can cite the latest
    // such receipt, even after the host has discarded its per-object action.
    // In flight, only a touch made after seeing this exact grant can replace it.
    const bool receipt = loose && (!apTrack || apTrack->resting) && sample.action <= aFacts.latestRest &&
                         (sample.action >= seen || (!apTrack && aFacts.joinedAt >= seen));
    // A real host placement can cross the grant or rest it supersedes in the local inbox.
    const bool placement = sender == aFacts.host && loose && aEdit.change == BodyChange::Place;
    if (sample.action != seen && !(fromSave && !apTrack) && !receipt && !placement)
        return {};
    if (apTrack && sample.phase != BodyPhase::Standing && aEdit.change != BodyChange::Place &&
        (!Adjoins(apTrack->latest.root, sample.root, aFacts.indoors) || sample.parts.size() != apTrack->latest.parts.size()))
        return {};
    const bool active = apTrack && !apTrack->resting;
    const bool ours = active && apTrack->writer == sender;
    const bool held = active && apTrack->dragger != ActorLife{};
    BodyTrack next{sample, sender};
    switch (aEdit.change)
    {
    case BodyChange::Touch:
        if (!loose || !aFacts.eligible)
            return {};
        break;
    case BodyChange::Spread:
        if (!loose || active || !aFacts.sourceMoving || sample.id == aEdit.source)
            return {};
        break;
    case BodyChange::Wake:
        if (loose)
        {
            if (sender != aFacts.host || active)
                return {};
        }
        else if (sender != aFacts.owner || held || sample.phase == BodyPhase::Standing ||
                 (active && (apTrack->latest.phase == sample.phase || apTrack->latest.phase == BodyPhase::Dead)))
            return {};
        break;
    case BodyChange::Place:
        if (sender != aFacts.host || !loose)
            return {};
        return SetDown(sample, aFacts.host);
    case BodyChange::Drag:
        if (!dead || !aFacts.eligible || aFacts.handBusy || held)
            return {};
        if (apTrack)
        {
            // Preserve the accepted bones across the change of writer. The new
            // holder keeps its local solver and supplies the next real sample.
            next.latest = apTrack->latest;
            next.latest.tick = sample.tick;
        }
        next.dragger = aEdit.player;
        break;
    case BodyChange::Release:
        if (!ours || !held || apTrack->dragger != aEdit.player || !dead)
            return {};
        break;
    case BodyChange::Rest:
        if (!ours || held || (!dead && !loose && sample.phase != BodyPhase::Down) ||
            sample.tick < apTrack->latest.tick ||
            sample.parts.size() != apTrack->latest.parts.size() || !Adjoins(apTrack->latest.root, sample.root, aFacts.indoors) ||
            sample.phase != apTrack->latest.phase)
            return {};
        // A living actor still owns the next wake and get-up even after a reliable rest.
        return SetDown(sample, sample.phase == BodyPhase::Down ? sender : aFacts.host);
    case BodyChange::Stand:
        if (!apTrack || apTrack->writer != sender || sample.phase != BodyPhase::Standing || sender != aFacts.owner ||
            (apTrack->latest.phase != BodyPhase::Down && apTrack->latest.phase != BodyPhase::Rising))
            return {};
        next.resting = true;
        break;
    default:
        return {};
    }
    return next;
}
} // namespace Coop
