#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <span>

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
// A caller comparison is valid only for the return immediately after the expected instruction.
[[nodiscard]] inline const uint8_t* Return(const uint8_t* apBase, std::ptrdiff_t aOffset, uintptr_t aTarget) noexcept
{
    constexpr std::ptrdiff_t length = 5;
    const auto* site = aOffset >= length ? Match(apBase, aOffset - length, aTarget) : nullptr;
    return site ? site + length : nullptr;
}

[[nodiscard]] inline const uint8_t* VirtualReturn(const uint8_t* apBase, std::ptrdiff_t aOffset,
                                                  std::span<const uint8_t> aInstruction) noexcept
{
    if (!apBase || aInstruction.empty() || aOffset < std::ssize(aInstruction))
        return nullptr;
    const auto* end = apBase + aOffset;
    return std::memcmp(end - aInstruction.size(), aInstruction.data(), aInstruction.size()) == 0 ? end : nullptr;
}
} // namespace DirectCall
