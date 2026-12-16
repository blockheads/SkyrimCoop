#include <algorithm>
#include <core/rules/Body.h>
#include <physics/rules/LocalFlight.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>

namespace Coop
{
ItemStep DecideItem(const LooseItem& aItem, const Grip* apPrior)
{
    if (!aItem.present)
        return ItemStep::Remove;
    if (aItem.grip)
        return ItemStep::Hold;
    return apPrior && apPrior->writer != PlayerId{} && apPrior->action == aItem.pose.action ? ItemStep::Release
                                                                                            : ItemStep::Leave;
}

BodyWatch WatchRelease(const Grip& aPrior, PlayerId aHere, uint64_t aNow)
{
    // Inventory has already freed the mouse springs. The former carrier now
    // samples the real flight, including any impulse delivered on release.
    return {aPrior.writer == aHere ? BodyStage::ReleasedHere : BodyStage::ReleasedAway, {}, aNow + 500};
}

bool AcceptsTrack(const BodyTrack* apOld, const BodyTrack& aNext, bool aHeld)
{
    if (!ValidBody(aNext.latest) || (apOld && apOld->latest.action > aNext.latest.action))
        return false;
    return !aHeld || aNext.latest.id.life != LifeId{};
}

ActionId LatestRest(ActionId aLast, const BodyTrack& aTrack)
{
    return aTrack.resting && aTrack.latest.id.life == LifeId{} ? std::max(aLast, aTrack.latest.action) : aLast;
}

bool LosesDrag(const BodyTrack* apPrevious, ActorLife aNext, PlayerId aHere)
{
    return apPrevious && apPrevious->writer == aHere && apPrevious->dragger != ActorLife{} &&
           apPrevious->dragger != aNext;
}

bool StaysKnocked(bool aKnocked, const BodyTrack& aNext)
{
    return aKnocked && aNext.latest.phase == BodyPhase::Rising;
}

bool KeepsAnchor(BodyStage aStage)
{
    // The anchor is the placement this game is still writing.
    return PendingAxis(aStage) || aStage == BodyStage::AwaitingPlacement;
}

RootTakeover DecideTakeover(const BodyTrack* apCurrent, const MotionState& aRoot, PlayerId aHere)
{
    if (!apCurrent || aRoot.latest.action <= apCurrent->latest.action)
        return {};
    // A landing replaces the falling body with a restored (tick zero)
    // root. A normal writer change also supplies its new body track.
    return {true, aRoot.resting && !aRoot.latest.tick && apCurrent->latest.phase == BodyPhase::Dead,
            LosesDrag(apCurrent, aRoot.driver, aHere)};
}

bool OwnsBody(const CopyView& aActors, const MotionState* apRoot, const BodySample& aSample)
{
    const auto row = aActors.actors.find(aSample.id.subject);
    const ActorLife life{aSample.id.subject, aSample.id.life};
    const bool dead = aSample.phase == BodyPhase::Dead;
    if (row == aActors.actors.end())
        return false;
    const auto& record = row->second.record;
    if (record.actor.body != life || record.actor.state.dead != dead)
        return false;
    // Whoever starts a fall keeps writing it.
    return (dead && apRoot && apRoot->latest.body == life ? apRoot->writer : record.owner) == aActors.here;
}

std::optional<Grip> MovingGrip(BodyId aId, const Grip* apItem, const BodyTrack* apTrack)
{
    if (aId.life == LifeId{} && apItem && apItem->writer != PlayerId{})
        return *apItem;
    if (apTrack && !apTrack->resting)
        return Grip{apTrack->writer, apTrack->latest.action};
    return {};
}

RecordPlan DecideRecord(const BodyTrack& aTrack, const BodySample& aAnchor, const BodySample& aNow)
{
    const auto& last = aTrack.latest;
    if (aNow.phase != last.phase || aNow.parts.size() != last.parts.size())
        return {};
    const bool moved = !SamePose(aAnchor, aNow);
    const bool actor = aNow.phase == BodyPhase::Down || aNow.phase == BodyPhase::Dead;
    if (actor && aTrack.dragger == ActorLife{} && QuietBody(aAnchor, aNow))
        return {RecordWork::Rest, moved};
    return {SendBody(last, aNow) ? RecordWork::Send : RecordWork::Keep, moved};
}

bool JoinsPile(const BodyRead& aRead, BodyStage aStage, const BodyTrack* apTrack, const BodySample& aAnchor,
               PlayerId aHere)
{
    return aRead.sample.id.life == LifeId{} && !aRead.held && aStage == BodyStage::Watching && apTrack &&
           !apTrack->resting && apTrack->writer == aHere && SamePose(aAnchor, aRead.sample);
}

BodyContact AttributeContact(const BodyWatch& aWatch, const ContactSeen& aAwaited,
                             std::span<const ContactSeen> aContacts, PlayerId aHere)
{
    // The solver can move a plate before the bucket's grant comes back.
    // Remember the source even if it has already bounced away by then.
    BodyContact result{aWatch.source};
    const auto ours = [&](const ContactSeen& aSeen) { return aSeen.moving && aSeen.moving->writer == aHere; };
    for (const auto& other : aContacts)
    {
        if (other.moving && ours(other) && (!other.gripped || other.held))
            return {other.id, other.moving->action};
        const bool released = other.stage == BodyStage::ReleasedHere || other.stage == BodyStage::ClaimingThrow;
        if (result.source == BodyId{} && (ours(other) || released || other.touched))
            result.source = other.id;
    }
    if (aWatch.stage == BodyStage::AwaitingSource && !aAwaited.gripped && aAwaited.moving && ours(aAwaited))
        result.action = aAwaited.moving->action;
    return result;
}

ItemUse DecideItemUse(const BodySample& aSample, const LooseItem* apItem)
{
    if (!ValidBody(aSample) || (apItem && !apItem->present))
        return ItemUse::Ignore;
    return apItem && apItem->grip ? ItemUse::Held : ItemUse::Free;
}

void PresentHold(BodyCommand& aCommand, const BodyRead& aRead, const LooseItem& aItem, PlayerId aHere)
{
    // This player's own springs hold the body. Another's hold needs support here.
    aCommand.group = aItem.grip && aItem.grip->writer == aHere ? BodyGroup::Moving : BodyGroup::Played;
    aCommand.supported = aCommand.group == BodyGroup::Played;
    if (aCommand.supported)
        SupportHold(aCommand, aRead, aItem.pose);
}

bool FollowsNode(const BodyRead& aRead)
{
    return aRead.nodeBehind && !aRead.held;
}

ActionId CitedAction(BodyId aId, const BodyTrack* apTrack, const LooseItem* apItem, ActionId aLastRest,
                     ActionId aHostRest)
{
    if (NeedsSource(aId, apTrack))
        return std::max(aLastRest, apItem ? apItem->pose.action : ActionId{});
    return apTrack ? apTrack->latest.action : aHostRest;
}

bool NeedsSource(BodyId aId, const BodyTrack* apTrack)
{
    return aId.life == LifeId{} && (!apTrack || apTrack->resting);
}

bool ForgetsKnock(const BodyTrack& aTrack, bool aNewModel)
{
    // Standing replaces the first bone's identity with the scene node.
    // A late viewer may start a get-up once, even across this change.
    return aNewModel && aTrack.latest.phase != BodyPhase::Rising;
}

bool RemembersKnock(KnockStep aStep, BodyPhase aSeen)
{
    return aStep == KnockStep::Knock || aSeen == BodyPhase::Down || aSeen == BodyPhase::Rising;
}

ReplayUse DecideBodyReplay(BodyPhase aSeen, BodyPhase aGoal)
{
    if (aGoal == BodyPhase::Standing)
        return aSeen == BodyPhase::Standing ? ReplayUse::Settle : ReplayUse::Wait;
    if (aSeen == BodyPhase::Standing || (aSeen == BodyPhase::Dead) != (aGoal == BodyPhase::Dead))
        return ReplayUse::Wait;
    return ReplayUse::Play;
}

bool IsPlaced(BodyStage aStage)
{
    return aStage == BodyStage::Placed || aStage == BodyStage::Confirmed;
}

FollowResult AfterFollow(const BodyTrack& aTrack, BodyStage aStage, BodyWrite aWrite)
{
    if (!aTrack.resting)
        return {BodyGroup::Played};
    return {BodyGroup::Original, AfterWrite(aStage, aWrite)};
}

WatchUse DecideWatch(BodyStage aStage, const BodyTrack* apTrack, bool aPoll)
{
    if (aPoll || (aStage != BodyStage::Settled && aStage != BodyStage::Missing))
        return WatchUse::Read;
    return apTrack && apTrack->latest.phase == BodyPhase::Dead ? WatchUse::Sleeping : WatchUse::Skip;
}

bool NeedsMotion(uint64_t aModel, uint64_t aApplied)
{
    // SetMotionType is a script command, not an update to repeat on the same 3D.
    return aModel && aModel != aApplied;
}

bool IsGone(BodyId aId, bool aLanded, bool aRetired, const ActorLife* apCurrent)
{
    return aId.life != LifeId{} && (aLanded || aRetired || (apCurrent && apCurrent->life != aId.life));
}

SweepStep DecideSweep(BodyStage aStage, const BodyTrack* apTrack, bool aSeen, bool aPoll)
{
    if (!apTrack)
        return aPoll && !aSeen ? SweepStep::Forget : SweepStep::Keep;
    if (aStage != BodyStage::Settled)
        return aPoll && !aSeen && apTrack->resting ? SweepStep::Missing : SweepStep::Keep;
    if (apTrack->latest.phase == BodyPhase::Standing)
        return SweepStep::Forget;
    return aPoll ? SweepStep::AskRest : SweepStep::Keep;
}

bool GuestDropsRest(BodyId aId, bool aSeen)
{
    return !aSeen && aId.life == LifeId{};
}

bool StaysWatched(BodyId aId, const BodyRead* apSeen)
{
    // No new activation is guaranteed while an island is awake.
    return apSeen && apSeen->awake && aId.life == LifeId{};
}
} // namespace Coop
