#pragma once
#include <cstdint>
#include <optional>

namespace Coop
{
// A step longer than the frame wakes resting clutter. See physics.md, Havok's step.
[[nodiscard]] std::optional<float> HavokStep(float aFrameSeconds, uint32_t aMaxSteps);
} // namespace Coop
