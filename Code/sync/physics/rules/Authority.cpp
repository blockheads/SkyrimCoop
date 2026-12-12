#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <physics/rules/Authority.h>

namespace Coop
{
bool PlacedBody(SubjectId aObject)
{
    // Inventory also identifies a quest-created reference by its stable quest and alias.
    const auto quest = static_cast<uint64_t>(aObject) >> 32;
    return aObject != SubjectId{} && (quest ? quest < 0xFF000000 : aObject < SubjectId{0xFF000000});
}

bool ValidSetting(const BodySetting& aSetting)
{
    return PlacedBody(aSetting.object) && aSetting.motion >= 1 && aSetting.motion <= 7;
}

namespace
{
bool Finite(BodyVector aVector)
{
    return std::abs(aVector.x) < 1e7f && std::abs(aVector.y) < 1e7f && std::abs(aVector.z) < 1e7f;
}

bool ValidPart(const RigidPose& aPose)
{
    const auto& q = aPose.rotation;
    const auto norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    return Finite(aPose.position) && Finite(aPose.linear) && Finite(aPose.angular) && std::abs(norm - 1) < 0.001f;
}
} // namespace

bool ValidBody(const BodySample& aSample)
{
    const auto id = aSample.id;
    if (id.subject == SubjectId{} || !ValidLocation(aSample.root) || aSample.phase > BodyPhase::Standing ||
        (id.life == LifeId{}) != (aSample.phase == BodyPhase::Loose) ||
        (id.life == LifeId{} && !PlacedBody(id.subject)))
        return false;
    if (aSample.phase == BodyPhase::Standing)
        return aSample.parts.empty();
    return !aSample.parts.empty() && aSample.parts.size() <= 255 && std::ranges::all_of(aSample.parts, ValidPart);
}

bool AcceptBodySample(const BodyTrack* apTrack, PlayerId aWriter, const BodySample& aSample)
{
    if (!apTrack || apTrack->resting || apTrack->writer != aWriter)
        return false;
    const auto& last = apTrack->latest;
    return aSample.id == last.id && aSample.action == last.action && aSample.tick > last.tick &&
           aSample.phase == last.phase && aSample.parts.size() == last.parts.size() &&
           aSample.root.cell == last.root.cell && ValidBody(aSample);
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
    else if (aFacts.dead != dead || aFacts.owner == PlayerId{})
        return {};

    const auto seen = apTrack ? apTrack->latest.action : (aFacts.item ? aFacts.item->pose.action : ActionId{});
    // Direct pushes are ordered by the host even when both saw the same moving object.
    // They still cannot cross a grab, release or pickup.
    if (sample.action != seen && !(aEdit.change == BodyChange::Touch && apTrack && !apTrack->resting &&
                                   sample.action < seen && sample.action >= aFacts.barrier))
        return {};
    if (apTrack && sample.phase != BodyPhase::Standing && aEdit.change != BodyChange::Place &&
        (sample.root.cell != apTrack->latest.root.cell || sample.parts.size() != apTrack->latest.parts.size()))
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
        if (!ours || held || (!dead && !loose) || sample.tick < apTrack->latest.tick ||
            sample.parts.size() != apTrack->latest.parts.size() || sample.root.cell != apTrack->latest.root.cell ||
            sample.phase != apTrack->latest.phase)
            return {};
        return SetDown(sample, aFacts.host);
    case BodyChange::Stand:
        if (!ours || sample.phase != BodyPhase::Standing || sender != aFacts.owner)
            return {};
        next.resting = true;
        break;
    default:
        return {};
    }
    return next;
}
} // namespace Coop
