#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
void LeaveOnFirstCopy();
// Returns true once, on the frame the guest should disconnect.
[[nodiscard]] bool SawFirstCopy(uint64_t aFrame);
[[nodiscard]] nlohmann::json Departure(const nlohmann::json& aRequest, uint64_t aFrame);
[[nodiscard]] nlohmann::json Population(uint64_t aFrames, int64_t aFrameMs);
} // namespace TestHarness
