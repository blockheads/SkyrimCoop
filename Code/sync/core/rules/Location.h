#pragma once
#include <Values/ActorMotion.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <span>

namespace Coop
{
[[nodiscard]] inline bool Finite(std::span<const float> aNumbers)
{
    return std::ranges::all_of(aNumbers, [](float aNumber) { return std::isfinite(aNumber); });
}

[[nodiscard]] inline bool ValidLocation(const Location& aPlace)
{
    return aPlace.cell != SubjectId{} && std::isfinite(aPlace.x) && std::isfinite(aPlace.y) &&
           std::isfinite(aPlace.z) && std::isfinite(aPlace.pitch) && std::isfinite(aPlace.yaw);
}

// The same cell, or two whose positions are neighbours on the outdoor grid. Within one action that is a walk.
// aIndoors: either cell is known to be an interior (core/CellPort.h), which only a door leaves.
[[nodiscard]] inline bool Adjoins(const Location& aFrom, const Location& aTo, bool aIndoors)
{
    if (aFrom.cell == aTo.cell)
        return true;
    if (aIndoors)
        return false;
    const auto from = GridOf(aFrom.x, aFrom.y);
    const auto to = GridOf(aTo.x, aTo.y);
    return from && to && from != to && std::abs(from->x - to->x) <= 1 && std::abs(from->y - to->y) <= 1;
}
} // namespace Coop
