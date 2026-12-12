#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

// A 5-byte `call rel32` (E8) and where it goes, read before hooking a call site: the target may already be another
// plugin's hook, which ours then calls (docs/re/systems/hook-coexistence.md).
namespace DirectCall
{
[[nodiscard]] inline std::optional<uintptr_t> Target(const uint8_t* apSite) noexcept
{
    if (apSite[0] != 0xE8)
        return std::nullopt;
    int32_t displacement = 0;
    std::memcpy(&displacement, apSite + 1, sizeof(displacement));
    return reinterpret_cast<uintptr_t>(apSite) + 5 + static_cast<uintptr_t>(static_cast<intptr_t>(displacement));
}

[[nodiscard]] inline const uint8_t* Match(const uint8_t* apBase, std::ptrdiff_t aOffset, uintptr_t aTarget) noexcept
{
    if (!apBase || !aTarget)
        return nullptr;
    return Target(apBase + aOffset) == aTarget ? apBase + aOffset : nullptr;
}
} // namespace DirectCall
