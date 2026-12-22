#pragma once
#include <Values/Identity.h>
#include <cstdint>

namespace Coop
{
// A form defined by a loaded plugin has a stable id across games with the same load order.
[[nodiscard]] constexpr bool IsFileForm(uint32_t aForm)
{
    return aForm && aForm < 0xff000000;
}

// A save-created item reference as the loaded image holds it: every game that loaded that image names it alike.
// Bit 55 under the drops' FF byte: a DropId reaches it only after 2^55 actions.
[[nodiscard]] constexpr SubjectId ImageId(uint32_t aForm)
{
    return aForm >= 0xff000000 ? SubjectId{0xff80000000000000ULL | aForm} : SubjectId{};
}

[[nodiscard]] constexpr bool ImageSubject(SubjectId aObject)
{
    const auto value = static_cast<uint64_t>(aObject);
    return value >> 32 == 0xff800000 && static_cast<uint32_t>(value) >= 0xff000000;
}

// A local form and, when present, the engine handle that also has to resolve to it.
struct ObjectAddress
{
    uint32_t form{};
    uint32_t handle{};
    bool operator==(const ObjectAddress&) const = default;
};
} // namespace Coop
