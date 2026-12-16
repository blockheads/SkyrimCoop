#pragma once
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> GraphFixture(std::string_view aCommand, const nlohmann::json& aRequest);
// Start polling before the first local session update. Stop before a load or shutdown.
void PollGraphFixture();
void StopGraphFixture();
} // namespace TestHarness
