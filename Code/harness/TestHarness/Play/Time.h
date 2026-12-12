#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
void ReadTime(nlohmann::json& aGame);
[[nodiscard]] float ClockSpeed();
[[nodiscard]] nlohmann::json ReadSky(uint32_t aRegion);
} // namespace TestHarness
