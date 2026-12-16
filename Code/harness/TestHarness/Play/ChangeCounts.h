#pragma once
#include <nlohmann/json_fwd.hpp>

namespace TestHarness::ChangeCounts
{
[[nodiscard]] nlohmann::json Reset();
[[nodiscard]] nlohmann::json Read(bool aStop);
void Stop();
} // namespace TestHarness::ChangeCounts
