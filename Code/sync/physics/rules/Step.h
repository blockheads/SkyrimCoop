#pragma once
#include <optional>

namespace Coop
{
// Skyrim's own 1/60, unless the frame is shorter: a step longer than the frame wakes resting clutter.
// See physics.md, Havok's step.
[[nodiscard]] std::optional<float> HavokStep(float aFrameSeconds);
} // namespace Coop
