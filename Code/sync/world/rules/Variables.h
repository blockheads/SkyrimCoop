#pragma once
#include <optional>
#include <span>
#include <world/VariableTypes.h>

namespace Coop
{
[[nodiscard]] std::optional<float> BeastTotal(const GlobalReading& aPool, float aDelta);
[[nodiscard]] std::optional<uint16_t> GlobalTarget(std::span<const uint8_t> aCode, uint32_t aOpcode, uint32_t aOffset,
                                                    bool aSkip, bool aScan);
} // namespace Coop
