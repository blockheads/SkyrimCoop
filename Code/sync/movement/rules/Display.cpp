#include <algorithm>
#include <movement/rules/Display.h>
#include <movement/rules/Motion.h>
#include <movement/rules/Path.h>

namespace Coop
{
std::optional<FallenActor> FindFallen(const CopyView& aActors, const Representation& aRow,
                                      std::span<const ActorSource> aSources, const std::optional<Controller>& aSeen)
{
    const auto body = aRow.record.actor.body;
    const bool mine = aRow.record.owner == aActors.here;
    if (mine)
    {
        const auto source = std::ranges::find(aSources, body, &ActorSource::body);
        if (source != aSources.end())
            return *source;
    }
    if (!aSeen)
        return {};
    const auto& key = aSeen->key;
    // A player's corpse can be placed before its model returns. A copy must still be the registered one.
    if (key.world != aActors.world || key.body != body || !key.form || !key.registration ||
        (!key.model && !aRow.record.player) || (!mine && aRow.binding != key))
        return {};
    return key;
}

bool IsPositioned(const ActorKey& aKey, const PathTrack* apTrack, bool aRagdoll, PlayerId aHere)
{
    if (!apTrack || apTrack->state.latest.body != aKey.body)
        return false;
    // Something else holds it: a seat, a ragdoll or the ground.
    if (apTrack->attached || aRagdoll || apTrack->state.latest.place.lying)
        return true;
    return !apTrack->jump && (apTrack->state.writer == aHere || apTrack->landed.SameModel(aKey));
}

namespace
{
Location PathAt(const PathTrack& aTrack, uint64_t aTick)
{
    const auto& points = aTrack.points;
    if (points.size() == 1)
        return points.front().place;
    // A resting body stops at its last point. Only a moving one is carried a little past it.
    const auto through = aTrack.state.resting ? std::min(aTick, points.back().tick) : aTick;
    return Interpolate(points[0], points[1], through);
}
} // namespace

Location TargetAt(const PathTrack& aTrack, uint64_t aTick)
{
    return FollowPath(PathAt(aTrack, aTick), aTrack.correction, aTick);
}

JoinStep DecideJoin(const PathTrack& aTrack, const ActorSample& aPoint, uint64_t aTick)
{
    const auto& last = aTrack.points.back();
    // A stale snapshot's clock origin was replaced by a live one. Never interpolate backwards.
    if (aPoint.tick <= last.tick)
        return JoinStep::Restart;
    if (aTrack.predicted || aTrack.jump || last.tick >= aTick)
        return JoinStep::Follow;
    // With only a start, allow an ordinary first interval to begin immediately. If
    // opening samples were lost, the copy has instead been standing here for a while.
    return aTrack.points.size() > 1 || aPoint.tick < aTick || aTick - last.tick > 100 ? JoinStep::Predict
                                                                                      : JoinStep::Follow;
}

uint64_t InheritedTick(const PathTrack* apTrack, uint64_t aClock, uint64_t aNow)
{
    // Inherit the position on our timeline. An old writer can be ahead of us.
    return apTrack ? std::clamp(apTrack->points.back().tick, aClock, std::max(aNow, aClock)) : aClock;
}

std::optional<uint64_t> RewindInherited(const PathTrack& aTrack, uint64_t aPoint, uint64_t aClock)
{
    // The first live sample dates an inherited position that had no tick of its own.
    if (aTrack.state.latest.tick || aTrack.points.back().tick < aPoint)
        return {};
    return std::min(aClock, aPoint);
}

bool KeepsPath(const PathTrack* apTrack, const MotionState& aNext)
{
    return apTrack && apTrack->points.size() > 1 && FinishesPath(apTrack->state, aNext);
}

size_t PointsToDrop(const PathTrack& aTrack, uint64_t aThrough)
{
    constexpr size_t kMost = 256;
    const auto& points = aTrack.points;
    size_t drop = 0;
    while (points.size() - drop > 2 && (points[drop + 1].tick <= aThrough || points.size() - drop > kMost))
        ++drop;
    return drop;
}

bool Hitched(const PathTrack& aTrack, uint64_t aBefore, uint64_t aTick)
{
    return !aTrack.jump && aTrack.points.size() > 1 && aTick - aBefore > 250;
}

Correction Recorrect(const PathTrack& aTrack, uint64_t aTick)
{
    if (!aTrack.predicted || TargetAt(aTrack, aTick) == *aTrack.predicted)
        return aTrack.correction;
    return CorrectPath(*aTrack.predicted, PathAt(aTrack, aTick), aTick);
}

RagdollStep DecideRagdoll(const BodyTrack& aTrack)
{
    if (aTrack.latest.id.life == LifeId{})
        return RagdollStep::Ignore;
    return aTrack.latest.phase == BodyPhase::Standing ? RagdollStep::Stand : RagdollStep::Fall;
}

bool EndsHistory(const MovementHistory& aHistory, ActorLife aRetired)
{
    // A replacement can already have reported under the same subject.
    return !aHistory.sent || aHistory.sent->sample.body == aRetired;
}

bool ChangesWriter(const MotionState* apPrevious, const MotionState& aNext)
{
    return apPrevious && apPrevious->writer != aNext.writer;
}

bool IsAttached(const ActorSample& aLatest, std::optional<ActorLife> aDriving, std::span<const ActorLife> aAttached,
                std::span<const ActorLife> aPaired)
{
    // A playing pair owns both marks until the blow hands placement to the fall.
    return aDriving == aLatest.body || std::ranges::find(aAttached, aLatest.body) != aAttached.end() ||
           (!aLatest.place.lying && std::ranges::find(aPaired, aLatest.body) != aPaired.end());
}

BodyPlacement DecidePlacement(const PathTrack& aTrack, const Representation* apRow, std::optional<ActorLife> aDriving,
                              bool aRagdoll, PlayerId aHere)
{
    const auto& body = aTrack.state.latest.body;
    // Keep the native approach. A grant inherits the host's pre-mount position.
    if (aDriving == body)
        return aTrack.state.writer == aHere ? BodyPlacement::Granted : BodyPlacement::Approach;
    if (aRagdoll || aTrack.attached)
        return BodyPlacement::Held;
    if (apRow && apRow->record.actor.body == body && apRow->record.actor.state.dead)
        return PlaceFall(aTrack.state, aHere, aTrack.jump) ? BodyPlacement::Fall : BodyPlacement::Held;
    return BodyPlacement::Walk;
}

bool NeedsLanding(const PathTrack& aTrack, const std::optional<Controller>& aSeen, PlayerId aHere)
{
    // A rebuild starts at the live path, never at a guess made for its old controller.
    return aSeen && aSeen->key.model && aTrack.state.writer != aHere && !aTrack.landed.SameModel(aSeen->key);
}

bool PlacesAsArrival(const PathTrack& aTrack, const Location& aSeen, const Location& aTarget)
{
    // A restored landing starts a fresh stream at tick zero, even for a short same-cell recall.
    return (aTrack.jump && !aTrack.state.latest.tick) || ArrivesAt(aSeen, aTarget);
}

bool HasLanded(const std::optional<Controller>& aAfter, const ActorKey& aKey, const Location& aTarget)
{
    return aAfter && aAfter->key == aKey && Reached(aAfter->place, aTarget);
}

MoveStep DecideMoveStep(const StepSeen& aSeen, float aDelta)
{
    // The paired animation moves both of its actors.
    if (aSeen.paired)
        return MoveStep::Native;
    // A native door or reattachment can move an actor between publication and the job.
    if (!aSeen.goal || aDelta <= 0 || !aSeen.sameCell)
        return MoveStep::Hold;
    return aSeen.controller ? MoveStep::Walk : MoveStep::Place;
}

bool CanCorrectHeight(const HeightSeen& aSeen)
{
    return aSeen.sameCell && !aSeen.knocked && !aSeen.seated && !aSeen.paired && !aSeen.dead;
}

FallenStep DecideFallenMove(const FallenBody& aSeen, const Location& aPlace)
{
    // Only another player's copy follows the trip. The local player travels through 40438.
    // As for a living copy, moving the reference can be required to load its model.
    if (aSeen.cell != aPlace.cell)
        return aSeen.copy == CopyKind::Player ? FallenStep::Follow : FallenStep::Wait;
    return aSeen.lying ? FallenStep::Shift : FallenStep::Wait;
}
} // namespace Coop
