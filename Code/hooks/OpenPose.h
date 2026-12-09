#pragma once

#include <cstdint>
#include <optional>

namespace OpenPose
{
// The offset that starts a sequence at its end key on its next update (Update 72460: local time = time + offset at
// time 0; ComputeScaledTime 72474: times frequency, clamped unless it loops). None for a loop or no frequency.
inline std::optional<float> EndOffset(uint32_t aCycleType, float aFrequency, float aEndKeyTime) noexcept
{
    constexpr uint32_t cLoop = 0; // NiTimeController::CycleType::kLoop
    if (aCycleType == cLoop || !(aFrequency > 0.f))
        return std::nullopt;
    return aEndKeyTime / aFrequency;
}
} // namespace OpenPose
