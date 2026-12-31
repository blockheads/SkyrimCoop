#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>
#include <physics/rules/Watch.h>

namespace Coop
{
bool PendingAxis(BodyStage aStage)
{
    return aStage == BodyStage::AxisX || aStage == BodyStage::AxisY;
}

BodyWatch AfterGrant(BodyWatch aWatch, uint64_t aPendingTick, const BodyTrack& aGrant,
                     bool aDropped, PlayerId aLocal)
{
    // Earlier echoes can cross the final placement. Only its own reply
    // completes the edit. Otherwise the host briefly plays its old position.
    if (PendingAxis(aWatch.stage) ||
        (aWatch.stage == BodyStage::AwaitingPlacement && aPendingTick != aGrant.latest.tick))
        return aWatch;
    const bool holding = aGrant.dragger != ActorLife{} && aGrant.writer == aLocal;
    if ((aDropped || aWatch.stage == BodyStage::Refused) && !holding)
        return {BodyStage::Refused};
    return {};
}

BodyWatch AfterRefusal(BodyWatch aWatch, uint64_t aNow)
{
    // Only the former carrier can retry a throw that reached the host before
    // its previous hold was freed. An ordinary refused drag must let go.
    if (aWatch.stage == BodyStage::ClaimingThrow && aNow < aWatch.until)
        return {BodyStage::ReleasedHere, {}, aWatch.until};
    return {BodyStage::Refused};
}

BodyStage AfterWrite(BodyStage aStage, BodyWrite aWrite)
{
    switch (aWrite)
    {
    case BodyWrite::Place:
    case BodyWrite::PlaceAsleep:
        return BodyStage::Placed;
    case BodyWrite::Sleep:
        return BodyStage::Confirmed;
    case BodyWrite::None:
        return BodyStage::Settled;
    case BodyWrite::Steer:
        return aStage;
    }
    return aStage;
}

uint64_t ReachedTrack(uint64_t aReached, const BodySample* apPrevious, const BodySample& aNext)
{
    return aReached && apPrevious && SamePose(*apPrevious, aNext, 1.f, 0.05f) ? aReached : 0;
}

uint64_t ReachedRead(uint64_t aReached, const BodyRead& aRead, const BodyTrack& aTrack)
{
    return !aRead.touched && SamePose(aTrack.latest, aRead.sample, 1.f, 0.05f) ? aRead.model : aReached;
}

namespace
{
// 22053/22054 can supply X, Y, Z on consecutive frames. Look ahead only
// for an unfinished coordinate. Repeating the axis streams every sample
// one frame behind. A complete transform needs no lookahead.
BodyPlan AxisMove(BodyStage aStage, const BodyRead& aRead)
{
    if (aRead.axis == 'X' || aRead.axis == 'Y')
    {
        const auto axis = aRead.axis == 'X' ? BodyStage::AxisX : BodyStage::AxisY;
        if (!PendingAxis(aStage) || (aStage == BodyStage::AxisX && axis == BodyStage::AxisY))
            return {BodyTask::KeepAxis, {axis}};
        return {BodyTask::SendAxis, {axis}, BodyChange::Place};
    }
    return {ReferencePlaced(aRead) ? BodyTask::Edit : BodyTask::SendAxis, {BodyStage::AwaitingPlacement}, BodyChange::Place};
}

// A reply still due, a refused drag and a release elsewhere come before any new plan.
std::optional<BodyPlan> Unfinished(const BodyWatch& aWatch, const BodyRead& aRead, bool aPlacing, uint64_t aNow)
{
    using enum BodyStage;
    const bool asked =
        aWatch.stage == AwaitingReply || aWatch.stage == ClaimingThrow || aWatch.stage == AwaitingPlacement;
    if ((asked && !(aPlacing && ReferencePlaced(aRead))) ||
        (aWatch.stage == ReleasedAway && !aRead.touched && aNow < aWatch.until))
        return BodyPlan{BodyTask::Wait, aWatch};
    if (aWatch.stage == Refused && aRead.held)
        return BodyPlan{BodyTask::Release, aWatch};
    return {};
}

// What pushed this body may still be waiting for its own grant. Give it half a second.
std::optional<BodyPlan> AwaitSource(const BodyWatch& aWatch, const BodyFrameFacts& aFrame)
{
    if (aWatch.stage == BodyStage::AwaitingSource)
        return aFrame.now < aWatch.until ? std::optional{BodyPlan{BodyTask::Wait, aWatch}} : std::nullopt;
    if (aFrame.contact.source == BodyId{})
        return {};
    return BodyPlan{BodyTask::Wait, {BodyStage::AwaitingSource, aFrame.contact.source, aFrame.now + 500}};
}

// How far this game has come with the track's rest.
BodyStage RestStage(const BodyWatch& aWatch, const BodyRead& aRead, const BodyTrack* apTrack,
                    const BodyFrameFacts& aFrame)
{
    using enum BodyStage;
    if (!apTrack || !apTrack->resting)
        return Watching;
    if (apTrack->writer == aFrame.here && apTrack->latest.phase == BodyPhase::Down)
        return Settled; // The real actor's timer owns its get-up.
    if (aWatch.stage == Missing || aWatch.stage == Refused || aFrame.model != aRead.model)
        return Watching;
    return aWatch.stage == AwaitingSource ? Confirmed : aWatch.stage;
}

// No game moves this body yet.
BodyPlan PlanUntracked(const BodyRead& aRead, const BodySample& aAnchor, const BodyFrameFacts& aFrame, bool aMoved)
{
    const bool loose = aRead.sample.phase == BodyPhase::Loose;
    if (loose && !aFrame.host && !aRead.held && (aMoved || aRead.changed))
        return {BodyTask::Ask, {BodyStage::AwaitingReply}};
    if (!loose || (!aRead.awake && aFrame.now >= aAnchor.tick && aFrame.now - aAnchor.tick >= 1000))
        return {BodyTask::Forget};
    return {};
}

// A body that has settled. Only a game that watches it puts it back on its rest.
BodyPlan PlanSettled(const BodyRead& aRead, const BodySample& aRest, const BodyFrameFacts& aFrame, bool aMoved)
{
    using enum BodyStage;
    const auto& sample = aRead.sample;
    if (sample.phase == BodyPhase::Loose ? aFrame.host : aFrame.owner)
        return {BodyTask::Wait, {Settled}};
    // A wake that left a jointed group asleep off the rest (its joints settle it), or one loose body a later push
    // left there (KeepRest): place it again.
    if ((JointedGroup(sample) || SingleBody(sample)) && !aRead.awake && aFrame.repairs < kRestRepairs &&
        !SamePose(aRest, sample))
        return {BodyTask::Repair, {Placed}};
    if (aMoved)
        return {BodyTask::Present, {Placed}}; // Recover a wake by steering, without a second teleport.
    return {aRest.phase == BodyPhase::Down ? BodyTask::Hold : BodyTask::Wait, {Settled}};
}
} // namespace

BodyPlan PlanBody(BodyWatch aWatch, const BodyRead& aRead, const BodySample& aAnchor,
                  const BodyTrack* apTrack, const BodyFrameFacts& aFrame)
{
    using enum BodyStage;
    const auto& sample = aRead.sample;
    const bool loose = sample.phase == BodyPhase::Loose;
    const bool placing = loose && aFrame.host && !aRead.held;
    if (placing && (PendingAxis(aWatch.stage) || aRead.axis))
        return AxisMove(aWatch.stage, aRead);
    if (const auto wait = Unfinished(aWatch, aRead, placing, aFrame.now))
        return *wait;
    if (apTrack && apTrack->latest.phase == BodyPhase::Standing)
        return {BodyTask::Present};
    const bool resting = apTrack && apTrack->resting;
    // A body woken on a rest (or after DropRest / in a fresh pile) must move off its anchor (1 u or 0.05 rad) before
    // the host claims Wake; only Spread on an untracked contact with a body this game moves uses InMotion directly.
    const bool moved = !SamePose(aAnchor, sample, 1.f, 0.05f);
    const bool spreadMoved = resting ? moved : InMotion(sample) || !SamePose(aAnchor, sample);
    const bool released = aWatch.stage == ReleasedHere;
    const bool spread = loose && spreadMoved && !aRead.held && !aRead.touched && !ReferencePlaced(aRead) && !released &&
                        (!apTrack || resting);
    if (spread && aFrame.contact.action == ActionId{})
        if (const auto wait = AwaitSource(aWatch, aFrame))
            return *wait;

    const auto stage = RestStage(aWatch, aRead, apTrack, aFrame);
    const bool settling = resting && stage != Settled && stage != Confirmed;
    const bool reached = resting && (stage == Placed || (aFrame.reached && aWatch.stage != Missing));
    const BodyObservation facts{aFrame.here, aFrame.host, aFrame.owner, released, moved, !apTrack && aFrame.fresh,
                                settling, spread && aFrame.contact.action != ActionId{}, reached};
    if (const auto change = ObserveBody(aRead, apTrack, facts))
    {
        if (released && *change == BodyChange::Touch)
            return {BodyTask::Edit, {ClaimingThrow, {}, aWatch.until}, *change};
        return {BodyTask::Edit, {*change == BodyChange::Place ? AwaitingPlacement : AwaitingReply}, *change};
    }
    if (!apTrack)
        return PlanUntracked(aRead, aAnchor, aFrame, moved);
    if (!resting && apTrack->writer == aFrame.here)
        return {BodyTask::Record};
    if (aRead.held)
        return {BodyTask::Release, {stage}};
    return stage == Settled ? PlanSettled(aRead, apTrack->latest, aFrame, moved) : BodyPlan{BodyTask::Present, {stage}};
}
} // namespace Coop
