#pragma once

#include <cstdint>
#include <cstring>
#include <optional>

// A 5-byte `call rel32` (E8) and where it goes, read before hooking a call site: the target may already be another
// plugin's hook, which ours then calls (docs/re/systems/hook-coexistence.md).
namespace Hooks
{
[[nodiscard]] inline std::optional<uintptr_t> CallTarget(const uint8_t* apSite) noexcept
{
    if (apSite[0] != 0xE8)
        return std::nullopt;
    int32_t displacement = 0;
    std::memcpy(&displacement, apSite + 1, sizeof(displacement));
    return reinterpret_cast<uintptr_t>(apSite) + 5 + static_cast<uintptr_t>(static_cast<intptr_t>(displacement));
}
} // namespace Hooks
