#pragma once
#include <inventory/ObjectTypes.h>

namespace Coop
{
enum class ObjectAction : uint8_t
{
    Remove,
    Keep,
    Place,
    ClearHand,
    Confirm
};

struct ObjectUpdate
{
    ObjectAction action{ObjectAction::Keep};
    std::optional<Pose> release;
    Placement afterRelease{};
};

[[nodiscard]] bool CanPlace(const LooseItem& aItem);
[[nodiscard]] std::optional<ObjectWork> AfterRefusal(const LooseItem* apKnown, const ObjectWork* apWork,
                                                     std::optional<NativeGrip> aHand, const Unavailable& aRefusal);
[[nodiscard]] std::optional<ObjectUpdate> DecideObject(PlayerId aHere, const LooseItem* apOld, const LooseItem& aItem,
                                                       const ObjectWork* apWork);
[[nodiscard]] std::optional<ActorLife> PendingTap(const ObjectStep& aStep);
[[nodiscard]] bool BlocksSave(const ObjectWork& aWork);

[[nodiscard]] ClearStep DecideClear(SubjectId aId, const LocalObject& aSeen, std::optional<NativeGrip> aHand,
                                    std::optional<NativeGrip> aRefused = {});
[[nodiscard]] FollowUp AfterClear(ClearStep aAttempted, ClearStep aNext);
[[nodiscard]] Placement AfterPlacement(BodyAccess aResult);

enum class PlacementStep : uint8_t
{
    Skip,
    Free,
    Place,
    Absent
};
struct ObjectWake
{
    bool place{}, clearTap{}, retryTap{};
};
enum class LocalTap : uint8_t
{
    Wait,
    Ignore,
    Request
};
struct CollectPlan
{
    FollowUp follow{};
    int32_t held{};
    bool reject{};
};
struct PickupResult
{
    int32_t credit{};
    FollowUp follow{};
};

[[nodiscard]] bool CancelTap(const ObjectStep& aStep, ActorLife aCurrent);
[[nodiscard]] bool ReleasePlacement(LifeId aLife, const ObjectWork* apWork, const LooseItem* apItem, ActionId aAction);
[[nodiscard]] bool NewLanding(const LooseItem& aItem, const LooseItem* apOld);
[[nodiscard]] PlacementStep NextPlacement(const ObjectWork& aWork, const LooseItem* apItem, bool aGrips);
[[nodiscard]] bool FreeBeforeUse(const ObjectStep& aStep);
[[nodiscard]] bool CollectNow(const ObjectStep& aStep, SubjectId aObject, const LocalObject& aSeen);
[[nodiscard]] ObjectWake WakeObject(const LooseItem* apItem, const ObjectWork* apWork, PlayerId aHere,
                                    ActorLife aActor);
[[nodiscard]] bool ResumeCollection(const ObjectWork& aWork);
[[nodiscard]] LocalTap StartTap(const LocalObject& aSeen, const ObjectWork* apWork);
[[nodiscard]] bool CanTap(bool aPresenting, bool aAccepting);
[[nodiscard]] CollectPlan PrepareCollection(bool aPending, const std::optional<Bag>& aBefore,
                                            const Quantity& aStack, const LocalObject& aSeen);
[[nodiscard]] PickupResult AfterCollection(bool aCalled, int32_t aCount);
} // namespace Coop
