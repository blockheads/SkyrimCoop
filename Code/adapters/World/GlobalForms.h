#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>

struct Script;
struct TESGlobal;

namespace Coop::Native
{
[[nodiscard]] std::array<const TESGlobal*, 2> PointPools();
[[nodiscard]] bool PointPool(const TESGlobal& aGlobal);
using TargetIndex = std::optional<uint16_t> (*)(std::span<const uint8_t>, uint32_t, uint32_t, bool, bool);
[[nodiscard]] const TESGlobal* Assigned(Script* apScript, uint32_t aOpcode, uint32_t aOffset, bool aSkip, bool aScan,
                                        TargetIndex aIndex);
// Only IDs survive a callback. Character values always come from the currently installed player.
[[nodiscard]] bool ObserveCounter(const TESGlobal& aGlobal, bool aPersonal, float aBefore);
void ForgetCounters();
void RememberCounters(const std::map<uint32_t, float>& aValues);
[[nodiscard]] std::optional<std::map<uint32_t, float>> ReadCounters();
[[nodiscard]] bool RestoreCounters(const std::map<uint32_t, float>& aValues);
} // namespace Coop::Native
