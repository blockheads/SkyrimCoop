#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
[[nodiscard]] nlohmann::json Population(uint64_t aFrames, int64_t aFrameMs);
}
