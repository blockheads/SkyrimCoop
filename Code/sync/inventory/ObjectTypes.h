#pragma once
#include <inventory/InventoryTypes.h>
#include <variant>

namespace Coop
{
// A grab may be in flight when a tap arrives. Its answer belongs to that press alone.
struct AwaitReference
{
    ActorLife actor;
};
struct ReleaseHand
{
    NativeGrip press;
};
struct RemoveReference
{
};
struct CollectStack
{
    Quantity stack;
    bool bought{};
};
using ObjectStep =
    std::variant<std::monostate, AwaitReference, RollCorrection, ReleaseHand, RemoveReference, CollectStack>;
struct ObjectWork
{
    ObjectStep step;
    std::optional<Attempt> claim;
    bool waiting{};
    Placement placement{};
};
} // namespace Coop
