#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <span>

struct Script;
struct TESGlobal;

namespace Coop::Native
{
using TargetIndex = std::optional<uint16_t> (*)(std::span<const uint8_t>, uint32_t, uint32_t, bool, bool);
[[nodiscard]] const TESGlobal* Assigned(Script* apScript, uint32_t aOpcode, uint32_t aOffset, bool aSkip, bool aScan,
                                        TargetIndex aIndex);
[[nodiscard]] std::optional<std::map<uint32_t, float>> ReadCounters();
[[nodiscard]] bool RestoreCounters(const std::map<uint32_t, float>& aValues);
} // namespace Coop::Native
