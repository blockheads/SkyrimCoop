#pragma once

#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
// Sample between frames while pair_status is armed. Stop before tearing down the local session.
void PollPairStatus();
void StopPairStatus();
[[nodiscard]] nlohmann::json PairStatus(const nlohmann::json& aRequest);
} // namespace TestHarness
