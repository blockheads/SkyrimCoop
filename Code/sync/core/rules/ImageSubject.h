#pragma once
#include <Values/Identity.h>

namespace Coop
{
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

// An item dropped or placed while the party plays (DropId): the FF byte, bit 55 clear, then its action.
[[nodiscard]] constexpr bool SessionDrop(SubjectId aObject)
{
    const auto value = static_cast<uint64_t>(aObject);
    return value >> 55 == 0x1fe && (value & ((1ULL << 55) - 1)) != 0;
}
} // namespace Coop
