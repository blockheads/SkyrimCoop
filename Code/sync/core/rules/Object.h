#pragma once
#include <Values/WorldObject.h>

namespace Coop
{
[[nodiscard]] inline bool ValidObject(ObjectId aId)
{
    return aId.form && (aId.form >= 0xff000000) == (aId.birth != ActionId{});
}
} // namespace Coop
