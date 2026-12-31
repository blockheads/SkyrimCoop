#pragma once
#include <Values/WorldObject.h>

namespace Coop
{
[[nodiscard]] inline bool ValidObject(ObjectId aId)
{
    return aId.form && IsCreated(aId.form) == (aId.birth != ActionId{});
}
} // namespace Coop
