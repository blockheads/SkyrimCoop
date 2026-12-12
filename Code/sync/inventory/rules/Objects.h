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
} // namespace Coop
