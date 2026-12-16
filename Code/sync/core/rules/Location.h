#pragma once
#include <Values/ActorMotion.h>
#include <cmath>

namespace Coop
{
[[nodiscard]] inline bool ValidLocation(const Location& aPlace)
{
    return aPlace.cell != SubjectId{} && std::isfinite(aPlace.x) && std::isfinite(aPlace.y) &&
           std::isfinite(aPlace.z) && std::isfinite(aPlace.pitch) && std::isfinite(aPlace.yaw);
}
} // namespace Coop
