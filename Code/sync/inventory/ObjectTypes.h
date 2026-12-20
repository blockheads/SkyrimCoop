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
// The host's pick for a placed leveled item, waiting for this game's reference (NotifyPlacedRoll).
struct HostPick
{
    ItemId base{};
};
using ObjectStep =
    std::variant<std::monostate, AwaitReference, RollCorrection, ReleaseHand, RemoveReference, CollectStack, HostPick>;
struct ObjectWork
{
    ObjectStep step;
    std::optional<Attempt> claim;
    bool waiting{};
    Placement placement{};
};
} // namespace Coop
