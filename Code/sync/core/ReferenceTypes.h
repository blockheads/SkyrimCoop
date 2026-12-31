#pragma once
#include <Values/Identity.h>
#include <cstdint>

namespace Coop
{
// A save-created item reference as the loaded image holds it: every game that loaded that image names it alike.
// Bit 55 under the drops' FF byte: a DropId reaches it only after 2^55 actions.
[[nodiscard]] constexpr SubjectId ImageId(uint32_t aForm)
{
    return IsCreated(aForm) ? SubjectId{0xff80000000000000ULL | aForm} : SubjectId{};
}

[[nodiscard]] constexpr bool ImageSubject(SubjectId aObject)
{
    const auto value = static_cast<uint64_t>(aObject);
    return value >> 32 == 0xff800000 && IsCreated(static_cast<uint32_t>(value));
}

// A local form and, when present, the engine handle that also has to resolve to it.
struct ObjectAddress
{
    uint32_t form{};
    uint32_t handle{};
    bool operator==(const ObjectAddress&) const = default;
};
} // namespace Coop
