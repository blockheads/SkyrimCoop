#pragma once
#include <Values/Identity.h>

namespace Coop
{
// Placed actors keep their form. Host-created actors have unrelated native numbers on the guests.
[[nodiscard]] constexpr SubjectId NpcSubject(uint32_t aForm)
{
    if (!aForm || aForm == kPlayerRef)
        return {};
    return aForm < 0xff000000 ? SubjectId{aForm} : SubjectId{(1ULL << 63) | aForm};
}
} // namespace Coop
