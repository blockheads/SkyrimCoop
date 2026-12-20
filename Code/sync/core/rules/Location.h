#pragma once
#include <Values/ActorMotion.h>
#include <cmath>
#include <cstdlib>

namespace Coop
{
[[nodiscard]] inline bool ValidLocation(const Location& aPlace)
{
    return aPlace.cell != SubjectId{} && std::isfinite(aPlace.x) && std::isfinite(aPlace.y) &&
           std::isfinite(aPlace.z) && std::isfinite(aPlace.pitch) && std::isfinite(aPlace.yaw);
}

// The same cell, or two whose positions are neighbours on the outdoor grid. Within one action that is a walk.
// aIndoors: either cell is known to be an interior (MovementPort::Indoors), which only a door leaves.
[[nodiscard]] inline bool Adjoins(const Location& aFrom, const Location& aTo, bool aIndoors = false)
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
