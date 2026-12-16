#pragma once
#include <Values/BodyMotion.h>
#include <copy/CopyTypes.h>
#include <movement/MovementTypes.h>
#include <span>

namespace Coop
{
// Who moves this body on this screen.
enum class BodyPlacement : uint8_t
{
    Approach, // Its rider's own mount approach.
    Granted,  // The same, once this game writes the horse.
    Held,     // A seat, a pair or a ragdoll.
    Fall,
    Walk
};

enum class JoinStep : uint8_t
{
    Follow,
    Restart,
    Predict
};

enum class RagdollStep : uint8_t
{
    Ignore,
    Stand,
    Fall
};

[[nodiscard]] std::optional<FallenActor> FindFallen(const CopyView& aActors, const Representation& aRow,
                                                    std::span<const ActorSource> aSources,
                                                    const std::optional<Controller>& aSeen);
[[nodiscard]] bool IsPositioned(const ActorKey& aKey, const PathTrack* apTrack, bool aRagdoll, PlayerId aHere);

[[nodiscard]] Location TargetAt(const PathTrack& aTrack, uint64_t aTick);
[[nodiscard]] JoinStep DecideJoin(const PathTrack& aTrack, const ActorSample& aPoint, uint64_t aTick);
[[nodiscard]] uint64_t InheritedTick(const PathTrack* apTrack, uint64_t aClock, uint64_t aNow);
[[nodiscard]] std::optional<uint64_t> RewindInherited(const PathTrack& aTrack, uint64_t aPoint, uint64_t aClock);
[[nodiscard]] bool KeepsPath(const PathTrack* apTrack, const MotionState& aNext);
[[nodiscard]] size_t PointsToDrop(const PathTrack& aTrack, uint64_t aThrough);
[[nodiscard]] bool Hitched(const PathTrack& aTrack, uint64_t aBefore, uint64_t aTick);
[[nodiscard]] Correction Recorrect(const PathTrack& aTrack, uint64_t aTick);

[[nodiscard]] RagdollStep DecideRagdoll(const BodyTrack& aTrack);
[[nodiscard]] bool EndsHistory(const MovementHistory& aHistory, ActorLife aRetired);
[[nodiscard]] bool ChangesWriter(const MotionState* apPrevious, const MotionState& aNext);

[[nodiscard]] bool IsAttached(const ActorSample& aLatest, std::optional<ActorLife> aDriving,
                              std::span<const ActorLife> aAttached, std::span<const ActorLife> aPaired);
[[nodiscard]] BodyPlacement DecidePlacement(const PathTrack& aTrack, const Representation* apRow,
                                            std::optional<ActorLife> aDriving, bool aRagdoll, PlayerId aHere);
[[nodiscard]] bool NeedsLanding(const PathTrack& aTrack, const std::optional<Controller>& aSeen, PlayerId aHere);
[[nodiscard]] bool PlacesAsArrival(const PathTrack& aTrack, const Location& aSeen, const Location& aTarget);
[[nodiscard]] bool HasLanded(const std::optional<Controller>& aAfter, const ActorKey& aKey, const Location& aTarget);
} // namespace Coop
