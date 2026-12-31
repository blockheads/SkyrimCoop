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

namespace
{
// The body is as the sender describes it: an ungripped item of these parts, or an actor in this state.
bool Matches(const BodyFacts& aFacts, const BodySample& aSample)
{
    if (aSample.phase != BodyPhase::Loose)
        return !aFacts.returning && aFacts.dead == (aSample.phase == BodyPhase::Dead) && aFacts.owner != PlayerId{};
    return aFacts.parts == aSample.parts.size() &&
           (!aFacts.item || (aFacts.item->present && !aFacts.item->grip && aSample.action >= aFacts.item->pose.action));
}

// The sender acts on the last thing that happened to the body, or has a reason not to know it.
bool UpToDate(const BodyFacts& aFacts, const BodyTrack* apTrack, const BodyEdit& aEdit)
{
    const auto& sample = aEdit.sample;
    const bool loose = sample.phase == BodyPhase::Loose;
    const auto initial = aFacts.item ? aFacts.item->pose.action : ActionId{};
    const auto seen = apTrack ? apTrack->latest.action : std::max(initial, aFacts.barrier);
    // A joiner's native save can contain the pose with no corresponding body action.
    const bool fromSave = !apTrack && aFacts.joinedAt >= aFacts.barrier && sample.action == initial;
    // Reliable rests arrive in order. A loose object at rest can cite the latest
    // such receipt, even after the host has discarded its per-object action.
    // In flight, only a touch made after seeing this exact grant can replace it.
    const bool receipt = loose && (!apTrack || apTrack->resting) && sample.action <= aFacts.latestRest &&
                         (sample.action >= seen || (!apTrack && aFacts.joinedAt >= seen));
    // A real host placement can cross the grant or rest it supersedes in the local inbox.
    const bool placement = loose && aFacts.sender == aFacts.host && aEdit.change == BodyChange::Place;
    return sample.action == seen || fromSave || receipt || placement;
}

// Only a placement or getting up moves a body away from its track, or changes its parts.
bool Continues(const BodyTrack& aTrack, const BodyEdit& aEdit, bool aIndoors)
{
    const auto& sample = aEdit.sample;
    return sample.phase == BodyPhase::Standing || aEdit.change == BodyChange::Place ||
           (Adjoins(aTrack.latest.root, sample.root, aIndoors) && sample.parts.size() == aTrack.latest.parts.size());
}

// Whether this change is the sender's to make now.
bool Allows(const BodyFacts& aFacts, const BodyTrack* apTrack, const BodyEdit& aEdit)
{
    const auto phase = aEdit.sample.phase;
    const auto sender = aFacts.sender;
    const bool loose = phase == BodyPhase::Loose, dead = phase == BodyPhase::Dead;
    const bool active = apTrack && !apTrack->resting;
    const bool ours = active && apTrack->writer == sender;
    const bool held = active && apTrack->dragger != ActorLife{};
    const auto last = apTrack ? apTrack->latest.phase : BodyPhase{};
    switch (aEdit.change)
    {
    case BodyChange::Touch:
        return loose && aFacts.eligible;
    case BodyChange::Spread:
        return loose && !active && aFacts.sourceMoving && aEdit.sample.id != aEdit.source;
    case BodyChange::Wake:
        if (loose)
            return sender == aFacts.host && !active;
        return sender == aFacts.owner && !held && phase != BodyPhase::Standing &&
               (!active || (last != phase && last != BodyPhase::Dead));
    case BodyChange::Place:
        return loose && sender == aFacts.host;
    case BodyChange::Drag:
        return dead && aFacts.eligible && !aFacts.handBusy && !held;
    case BodyChange::Release:
        return dead && ours && held && apTrack->dragger == aEdit.player;
    case BodyChange::Rest:
        return ours && !held && (dead || loose || phase == BodyPhase::Down) && last == phase &&
               aEdit.sample.tick >= apTrack->latest.tick;
    case BodyChange::Stand:
        return apTrack && apTrack->writer == sender && sender == aFacts.owner && phase == BodyPhase::Standing &&
               (last == BodyPhase::Down || last == BodyPhase::Rising);
    default:
        return false;
    }
}
} // namespace

std::optional<BodyTrack> DecideBody(const BodyFacts& aFacts, const BodyTrack* apTrack, const BodyEdit& aEdit)
{
    const auto& sample = aEdit.sample;
    const auto sender = aFacts.sender;
    if (!ValidBody(sample) || sender == PlayerId{} || !Matches(aFacts, sample) ||
        (apTrack && (apTrack->latest.id != sample.id || !Continues(*apTrack, aEdit, aFacts.indoors))) ||
        !UpToDate(aFacts, apTrack, aEdit) || !Allows(aFacts, apTrack, aEdit))
        return {};
    BodyTrack next{sample, sender};
    switch (aEdit.change)
    {
    case BodyChange::Place:
        return SetDown(sample, aFacts.host);
    case BodyChange::Rest:
        // A living actor still owns the next wake and get-up even after a reliable rest.
        return SetDown(sample, sample.phase == BodyPhase::Down ? sender : aFacts.host);
    case BodyChange::Drag:
        if (apTrack)
        {
            // Preserve the accepted bones across the change of writer. The new
            // holder keeps its local solver and supplies the next real sample.
            next.latest = apTrack->latest;
            next.latest.tick = sample.tick;
        }
        next.dragger = aEdit.player;
        break;
    case BodyChange::Stand:
        next.resting = true;
        break;
    default:
        break;
    }
    return next;
}
} // namespace Coop
