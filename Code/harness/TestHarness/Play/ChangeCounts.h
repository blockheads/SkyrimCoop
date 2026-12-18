#pragma once
#include <nlohmann/json.hpp>

namespace TestHarness::ChangeCounts
{
// aRequest may ask for callers' stacks (ChangeStacks.h); off otherwise.
[[nodiscard]] nlohmann::json Reset(const nlohmann::json& aRequest);
[[nodiscard]] nlohmann::json Read(bool aStop);
void Stop();
} // namespace TestHarness::ChangeCounts
