#pragma once

namespace Coop::Native
{
// The guest's permission check and the host's alarm must name the same owner (40533).
[[nodiscard]] auto TheftOwner(const auto& aItem)
{
    return aItem.ResolvedOwner();
}

[[nodiscard]] bool PickupTheft(const auto& aItem, const auto* apPlayer)
{
    return TheftOwner(aItem) && !aItem.IsAnOwner(apPlayer, true, false);
}
} // namespace Coop::Native
